"""Train Carmenta's 2x live-action luma network from scratch, using local portrait photos."""
import argparse, math, random, time
from pathlib import Path
import cv2
import numpy as np
import torch
from torch import nn
from torch.nn import functional as F

class Reconstruct(nn.Module):
    def __init__(self):
        super().__init__()
        channels=[1]+[16]*6+[4]
        self.layers=nn.ModuleList(nn.Conv2d(a,b,3,padding=1) for a,b in zip(channels,channels[1:]))
        for layer in self.layers:
            nn.init.zeros_(layer.bias)
        with torch.no_grad():
            self.layers[-1].weight.mul_(0.10)

    def forward(self,x):
        first=self.layers[0](x-0.5)
        z=first
        for i in range(1,5):
            z=F.relu(self.layers[i](z))
        z=self.layers[6](self.layers[5](z)+first)
        return F.pixel_shuffle(z,2)+F.interpolate(x,scale_factor=2,mode='nearest')

def pack(model,dest):
    chunks=[]
    offsets=[]
    for layer in model.layers:
        w=layer.weight.detach().cpu().numpy()
        b=layer.bias.detach().cpu().numpy()
        no,ni=w.shape[:2]
        offsets.append(sum(v.size for v in chunks)//4)
        w=w.reshape(no//4,4,max(1,ni//4),min(ni,4),3,3).transpose(4,5,2,0,3,1)
        chunks.extend([b.ravel(),w.ravel()])
    flat=np.concatenate(chunks)
    assert len(flat)==12340 and np.isfinite(flat).all()
    lines=['#pragma once','// Carmenta 2x live-action luma reconstruction. See docs/LIVE.md and tools/train_live.py.',
           '// Independent training from random initialization. SPDX-License-Identifier: GPL-3.0-only',
           'namespace livecnn {','inline constexpr int offsets[] = {'+', '.join(map(str,offsets))+'};',
           'inline constexpr float weights[] = {']
    for i in range(0,len(flat),4):
        lines.append('    '+', '.join(f'{v:.8e}f' for v in flat[i:i+4])+',')
    dest.write_text('\n'.join(lines+['};','}','']),encoding='ascii',newline='\n')

def faces(root):
    result=[]
    for path in sorted(root.glob('*.jpg')):
        im=cv2.imread(str(path),cv2.IMREAD_GRAYSCALE)
        if im is None or min(im.shape)<320:continue
        if min(im.shape)>1100:
            im=cv2.resize(im,None,fx=1000/min(im.shape),fy=1000/min(im.shape),interpolation=cv2.INTER_AREA)
        result.append((path.name,im))
    return result

def patch(photo,rng,randoms,side=48):
    h,w=photo.shape
    n=int(side*rng.choice([1,1,1,1.25,1.5,2,2.5]))
    for _ in range(4):
        # Bias toward textured areas of the portrait, while retaining flat backgrounds.
        y=rng.randint(0,h-n)
        x=rng.randint(0,w-n)
        clean=photo[y:y+n,x:x+n]
        if clean.std()>9:break
    if n!=side:clean=cv2.resize(clean,(side,side),interpolation=cv2.INTER_AREA)
    if rng.random()<0.5:clean=clean[:,::-1]
    if rng.random()<0.3:clean=clean.T
    clean=clean.astype('float32')/255
    clean=np.clip((clean-.5)*rng.uniform(.75,1.20)+rng.uniform(.37,.63),0,1)
    sigma=rng.uniform(.35,1.0) if rng.random()<.21 else rng.uniform(1.05,2.15)
    blur=cv2.GaussianBlur(clean,(13,13),sigma,sigmaY=sigma*rng.uniform(.72,1.28))
    low=cv2.resize(blur,(side//2,side//2),interpolation=cv2.INTER_AREA)
    if rng.random()<.52:low+=randoms.standard_normal(low.shape,dtype=np.float32)*rng.uniform(.0005,.009)
    low=(low*255+.5).clip(0,255).astype('uint8')
    if rng.random()<.42:
        low=cv2.imdecode(cv2.imencode('.jpg',low,[cv2.IMWRITE_JPEG_QUALITY,rng.randint(63,96)])[1],0)
    # A modest high-frequency target reduces softening from averaging different blur kernels.
    clean=clean+0.22*(clean-cv2.GaussianBlur(clean,(5,5),1.0))
    return low.astype('float32')/255,clean.clip(0,1)

def train(args):
    cv2.setNumThreads(1)
    torch.set_num_threads(args.threads)
    torch.manual_seed(21029)
    rng=random.Random(27213)
    randoms=np.random.default_rng(21029)
    dataset=faces(args.input)
    if len(dataset)<20:raise ValueError('At least 20 usable images required')
    args.out.mkdir(exist_ok=True,parents=True)
    (args.out/'images.txt').write_text('\n'.join(n for n,_ in dataset),encoding='utf8')
    # Reserve the last 12 portraits for evaluation and never draw patches from them.
    pool=[a for _,a in dataset[:-12]]
    print(len(pool),'training images',flush=True)
    model=Reconstruct().to(memory_format=torch.channels_last)
    opt=torch.optim.Adam(model.parameters(),lr=.0016,betas=(.9,.99))
    start=time.monotonic()
    recent=[]
    for i in range(1,args.steps+1):
        eta=.000055+.001545*(.5+.5*math.cos(math.pi*i/args.steps))
        opt.param_groups[0]['lr']=eta
        inp,tgt=zip(*(patch(rng.choice(pool),rng,randoms) for _ in range(12)))
        x=torch.from_numpy(np.stack(inp)[:,None]).contiguous(memory_format=torch.channels_last)
        y=torch.from_numpy(np.stack(tgt)[:,None])
        opt.zero_grad(set_to_none=True)
        delta=(model(x)-y)[:,:,6:-6,6:-6]
        loss=(delta.square()+.000009).sqrt().mean()+.15*(
            delta.diff(dim=2).abs().mean()+delta.diff(dim=3).abs().mean())
        loss.backward()
        nn.utils.clip_grad_norm_(model.parameters(),.2)
        opt.step()
        recent.append(loss.item())
        if i in (1,50) or i%250==0 or i==args.steps:
            print(i,round(time.monotonic()-start,1),round(np.mean(recent),6),round(eta,7),flush=True)
            recent=[]
        if i==50 or i%1000==0 or i==args.steps:
            torch.save(model.state_dict(),args.out/'next.pt')
            (args.out/'next.pt').replace(args.out/'last.pt')
            if i%4000==0 or i==args.steps:torch.save(model.state_dict(),args.out/f'live-{i}.pt')
            pack(model,args.out/'LiveWeights.h')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input',required=True,type=Path)
    parser.add_argument('--out',required=True,type=Path)
    parser.add_argument('--steps',type=int,default=16000)
    parser.add_argument('--threads',type=int,default=5)
    train(parser.parse_args())
