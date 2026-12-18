"""Compare two builds (for example Linux and Windows) on one AI battle.

HOST runs the authoritative worker and a replica, OTHER runs a second replica.
Both arguments are commands that accept --dedicated-worker/--dedicated-replica,
such as a wrapper script that sets HW_Data or starts Wine.
"""
import argparse
import struct
import subprocess
from protocol import *
from probe_worker import read

def start(command,mode,load):
    process=subprocess.Popen([command,mode],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
    process.stdin.write(envelope(WORKER_INIT,load));process.stdin.flush()
    return process

def request(process,kind,payload=b''):
    process.stdin.write(envelope(kind,payload));process.stdin.flush()
    return read(process.stdout)

def ships(process):
    kind,info=request(process,WORKER_INSPECT);assert kind==WORKER_INSPECT
    count=struct.unpack_from('<I',info)[0]
    return info[:40],info[40:40+count*24]

def run(args):
    config=default_config('GardenSalad%d')
    for index in range(3):
        config['slots'][index]=dict(kind=1 if index==0 else 2,race=index&1,difficulty=args.difficulty,team=index+1,
            ready=1,base=0x707070,stripe=0xffc040,emission=0xffc040,name=f'Probe {index}')
    load=LOAD_PREFIX.pack(1,0,1,3,0)+pack_config(config)
    processes=[]
    try:
        processes=[start(args.host,'--dedicated-worker',load),
            start(args.host,'--dedicated-replica',load),start(args.other,'--dedicated-replica',load)]
        signatures=[]
        for process in processes:
            kind,ready=read(process.stdout);assert kind==WORKER_READY
            signatures.append(ready[40:48])
        assert len(set(signatures))==1,'Initial worlds differ; check that both builds use the same game data'
        for frame in range(args.frames):
            kind,sync=request(processes[0],WORKER_STEP,struct.pack('<IH',frame,0))
            if kind==STOP:
                print(f'Battle ended at frame {frame}');break
            assert kind==WORKER_SYNC
            for process in processes[1:]:
                kind,response=request(process,WORKER_SYNC,sync)
                assert kind==WORKER_SYNC and response==sync,f'Replica rejected frame {frame}'
            if frame%64==63:
                assert ships(processes[1])==ships(processes[2]),f'Ship state differs at frame {frame}'
        count=struct.unpack_from('<I',ships(processes[1])[0])[0]
        print(f'PASS: {frame+1} frames, {count} ships, identical ship state on both builds')
    finally:
        for process in processes:process.kill();process.wait()

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('host');parser.add_argument('other')
    parser.add_argument('--frames',type=int,default=9600);parser.add_argument('--difficulty',type=int,choices=range(4),default=2)
    run(parser.parse_args())
