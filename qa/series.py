#!/usr/bin/env python3
"""Check a normalized Y115 R1 / 0.4.0 observation bundle offline. Never authorizes hardware."""
from pathlib import Path
import argparse
import hashlib
import json
import re
import runpy
import sys

BASE = Path(__file__).resolve().parents[1]
MAIN = runpy.run_path(str(BASE/'tools/status.py'))['verify']
IMAGES = json.loads((BASE/'qa/historical.json').read_text())
ORDER = {'direct':(), 'one04':('04',), 'one02':('02',), 'pair':('04','02')}
SCHEMA = 'y115-r1-observations/1'
FALSE = {'hardware_verified':False, 'release_authorized':False}


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def unique(pairs):
    obj = {}
    for k,v in pairs:
        need(k not in obj, 'duplicate JSON key: '+k)
        obj[k] = v
    return obj


def parse(data):
    def invalid(token):
        raise ValueError('non-finite number '+token)
    return json.loads(data.decode('utf-8'), object_pairs_hook=unique, parse_constant=invalid)


def read(path):
    need(not path.is_symlink() and path.is_file() and path.stat().st_size<=1048576,
         'missing, linked, or oversized '+path.name)
    return path.read_bytes()


def exact(obj, fields):
    need(type(obj) is dict and set(obj)==set(fields.split()), 'wrong fields: expected '+fields)


def number(n, low=0, high=2**53-1):
    need(type(n) is int and low<=n<=high, 'integer out of range')
    return n


def code(s):
    need(type(s) is str and re.fullmatch('[a-zA-Z0-9][a-zA-Z0-9_./:+-]{0,127}',s), 'invalid identifier')
    return s


def response(s, prefix):
    need(type(s) is str and len(s)<=4096 and s.startswith('OK '+prefix+' '), 'bad '+prefix+' response')
    out = {}
    for pair in s.split(' ')[2:]:
        need(re.fullmatch(r'[a-zA-Z][a-zA-Z0-9_]*=[a-zA-Z0-9_./:+-]+',pair),'malformed reply')
        k,v = pair.split('=')
        need(k not in out,'duplicate reply field')
        out[k]=v
    return out


def decimal(v,upper):
    need(type(v) is str and re.fullmatch('0|[1-9][0-9]{0,4}',v), 'bad counter')
    return number(int(v),0,upper)


def control(obs, binding, mode, previous=None, delta=0):
    need(obs['serial']==binding['serial'] and obs['port']==binding['port'], 'control identity')
    boot = code(obs['boot'])
    line = obs['main']
    f = response(line,'STATUS')
    need('locked' not in f, 'unexpected lock field for 0.4.0')
    need(MAIN(line,mode)['control_ok'],'main not stable '+mode)
    need(all(f.get(k)=='0' for k in ('aux1','aux2','host_wd','pulse_left')),'main reports auxiliary activity')
    need(f.get('reason') in ('0','1'), 'link reset or fault')
    seq=decimal(f.get('seq'),255)
    jobs=[]
    for j in ('1','2'):
        a=response(obs['aux'+j],'AUX'+j)
        need(all(a.get(k)=='0' for k in ('on','step','total','left_ms')), 'AUX'+j+' active or pending')
        jobs.append(decimal(a.get('job'),65535))
    if previous:
        need(previous['boot']==boot and previous['jobs']==jobs, 'restart or changed AUX job')
        need(seq==(previous['seq']+delta)%256, 'stale or skipped seq')
        need(f['reason']==('1' if mode=='OFF' else previous['reason']), 'wrong stop reason')
    return dict(boot=boot,jobs=jobs,seq=seq,reason=f['reason'])


def validate(man, captures, allow_sim=False):
    need(isinstance(man,dict) and man.get('schema')==SCHEMA, 'need structured traces, not a form summary')
    exact(man, 'schema kind run clock host endpoint window_ms after_ms delay_ms max_mv boards traces')
    # Only the example schema has been exercised. Never upgrade a file to field evidence.
    kind='sim' if allow_sim else 'field'
    need(man['kind']==kind, 'evidence class mismatch')
    def identifier(value):
        v=code(value)
        need(kind=='sim' or not v.upper().startswith('SIM-'),'synthetic placeholder')
        return v
    for k in ('run','clock','host','endpoint'):
        identifier(man[k])
    need(not re.search('Y115-R1-|1A86[:/]5722|USB-SW-RELAY',man['endpoint'],re.I),'CTL is not business endpoint')
    window=number(man['window_ms'],1)
    after=number(man['after_ms'],1)
    delay=number(man['delay_ms'],1)
    max_mv=number(man['max_mv'])
    boards=man['boards']
    exact(boards,'04 02')
    for ref,identity in boards.items():
        exact(identity,'serial port chip image_sha256')
        for token in identity.values():
            identifier(token)
        serial=identity['serial']
        need(serial in IMAGES and identity['image_sha256']==IMAGES[serial]['bin'],'unit/image mismatch')
    for key in ('serial','chip','port','image_sha256'):
        need(boards['04'][key].casefold()!=boards['02'][key].casefold(),'duplicate board '+key)
    exact(man['traces'],' '.join(ORDER))
    exact(captures,' '.join(ORDER))
    end=-1
    results={}
    used_ids=set()
    used_sums=set()
    challenges=set()
    for topology,brds in ORDER.items():
        data=captures[topology]
        sig=hashlib.sha256(data).hexdigest()
        need(sig==man['traces'][topology], 'trace digest mismatch')
        need(sig not in used_sums, 'reused trace content')
        used_sums.add(sig)
        record=parse(data)
        exact(record,'kind run capture topology host endpoint clock one_source j3_empty aux_unloaded continuous events')
        for k in ('kind','run','clock','host','endpoint'):
            need(record[k]==man[k], 'trace binding '+k)
        need(record['topology']==topology,'trace topology')
        cid=identifier(record['capture'])
        need(cid not in used_ids,'reused capture')
        used_ids.add(cid)
        for k in ('one_source','j3_empty','aux_unloaded','continuous'):
            need(record[k] is True,'gate '+k)
        events=record['events']
        need(type(events) is list and 1<=len(events)<=1000,'empty or oversized event series')
        ev={}
        states={}
        payload={}
        volts={}
        prev_t=end
        for idx,e in enumerate(events,1):
            need(type(e) is dict and number(e.get('n'),1)==idx, 'event gap or replay')
            t=number(e.get('ms'))
            need(t>prev_t,'nonmonotonic time or reused interval')
            prev_t=t
            what=code(e.get('event'))
            base='n ms event'
            if what in ('EMPTY','ATTACH','ENUM','TX','RX','DETACH','END'):
                exact(e,base+' endpoint'+(' hex' if what in ('TX','RX') else ''))
                need(e['endpoint']==man['endpoint'],'wrong event endpoint')
                if what in ('TX','RX'):
                    value=e['hex']
                    need(type(value) is str and re.fullmatch(r'(?:[0-9a-fA-F]{2}){4,64}',value),'invalid echo')
                    payload[what]=value.lower()
            elif what in ('CONNECT','DISCONNECT') and not brds:
                exact(e,base)
            elif what in ('PRE','DATA','OPEN','OFF','FINAL','RESIDUAL') and brds:
                b=code(e.get('board'))
                need(b in brds,'wrong physical label')
                if what=='RESIDUAL':
                    exact(e,base+' board mv')
                    volts[b]=abs(number(e['mv'],-max_mv,max_mv))
                elif what=='OPEN':
                    exact(e,base+' board port serial')
                    need(e['port']==boards[b]['port'] and e['serial']==boards[b]['serial'],'wrong OFF target')
                else:
                    exact(e,base+' board port serial boot main aux1 aux2')
                    identifier(e['boot'])
                    points=states.setdefault(b,[])
                    need(len(points)<4 and what==('PRE','DATA','OFF','FINAL')[len(points)],'wrong state order')
                    mode='DATA' if what=='DATA' else 'OFF'
                    points.append(control(e,boards[b],mode,points[-1] if points else None,
                                          3 if what in ('DATA','OFF') else 0))
                what+='_'+b
            else:
                raise ValueError('unexpected event '+what)
            need(what not in ev,'duplicate event '+what)
            ev[what]=t
        required={'EMPTY','ATTACH','ENUM','TX','RX','DETACH','END'}
        if brds:
            required.update(k+'_'+b for k in ('PRE','DATA','OPEN','OFF','FINAL','RESIDUAL') for b in brds)
        else:
            required.update(('CONNECT','DISCONNECT'))
        need(set(ev)==required,'missing mandatory event')
        need(ev['EMPTY']==events[0]['ms'] and ev['END']==prev_t, 'incomplete observation')
        if brds:
            need(max(ev['PRE_'+b] for b in brds)<min(ev['DATA_'+b] for b in brds),'preflight late')
            if len(brds)==2:
                need(ev['DATA_02']<ev['DATA_04'] and ev['OPEN_04']<ev['OPEN_02'],'unexpected topology sequence')
            start=max(ev['DATA_'+b] for b in brds)
            stop=min(ev['OPEN_'+b] for b in brds)
            for b in brds:
                need(ev['DATA_'+b]<ev['OPEN_'+b]<ev['OFF_'+b], 'OFF timing')
                need(ev['RESIDUAL_'+b]-ev['OFF_'+b]==delay, 'wrong residual sample time')
            quiet=max(ev['DETACH'],*(ev['OFF_'+b] for b in brds))
            for b in brds:
                need(ev['FINAL_'+b]>=quiet+after and ev['FINAL_'+b]>ev['RESIDUAL_'+b],
                     'missing final quiet interval')
        else:
            start,stop=ev['CONNECT'],ev['DISCONNECT']
            quiet=ev['DETACH']
        need(stop-start>=window,'insufficient simultaneous DATA')
        need(start<ev['ATTACH']<ev['ENUM']<ev['TX']<ev['RX']<stop, 'business events outside common window')
        need(ev['ENUM']-start<=window,'late enumeration')
        need(stop<ev['DETACH'] and ev['END']-quiet>=after,'detach or tail too short')
        need(payload['TX']==payload['RX'],'echo mismatch')
        need(payload['TX'] not in challenges,'replayed challenge')
        challenges.add(payload['TX'])
        end=prev_t
        results[topology]=dict(window_ms=stop-start,first_ms=ev['ENUM']-start,
                               echo_bytes=len(payload['TX'])//2, residual_abs_mv=volts,
                               peak_abs_mv=max(volts.values(),default=None),tail_ms=end-quiet)
    return dict(**FALSE,kind=kind,consistent=True,observations=results)


def check(folder,sim=False):
    man=parse(read(folder/'manifest.json'))
    return validate(man,{k:read(folder/(k+'.json')) for k in ORDER},sim)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sim',action='store_true',help='Require synthetic inputs, incompatible with field data')
    p.add_argument('folder',type=Path)
    args=p.parse_args()
    try:
        print(json.dumps(check(args.folder,args.sim),ensure_ascii=False,indent=2))
    except (ValueError,KeyError,TypeError,OSError,RecursionError) as err:
        print(json.dumps(dict(**FALSE,consistent=False,reason=str(err)),ensure_ascii=False))
        sys.exit(2)
