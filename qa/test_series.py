#!/usr/bin/env python3
"""Run offline counterexamples; re-hash mutated traces to exercise the semantic checks."""
import copy
import hashlib
import json
from pathlib import Path
import runpy
import unittest

HERE=Path(__file__).resolve().parent
S=runpy.run_path(str(HERE/'series.py'))
sim=HERE/'sim'
manifest=json.loads((sim/'manifest.json').read_bytes())
records={k:json.loads((sim/(k+'.json')).read_bytes()) for k in ('direct','one04','one02','pair')}


def encode(obj):
    return json.dumps(obj,ensure_ascii=False,indent=2).encode()+b'\n'


def at(doc,name,board=None,topology='pair'):
    return next(e for e in doc[topology]['events'] if e['event']==name and e.get('board')==board)


def stamp(doc):
    for cap in doc.values():
        cap['events'].sort(key=lambda e:e['ms'])
        for i,e in enumerate(cap['events'],1):
            e['n']=i


def bundle(m,r):
    m=copy.deepcopy(m)
    raw={k:encode(row) for k,row in r.items()}
    m['traces']={k:hashlib.sha256(b).hexdigest() for k,b in raw.items()}
    return m,raw


def event(name,b=None,**fields):
    return lambda m,r:at(r,name,b).update(fields)


def edit(name,b,k,x,y):
    def mutate(m,r):
        row=at(r,name,b)
        if x not in row[k]:
            raise AssertionError('missing mutation target')
        row[k]=row[k].replace(x,y)
    return mutate


def timing(name,b,t):
    def mutate(m,r):
        at(r,name,b)['ms']=60000+t
        stamp(r)
    return mutate


def add(kind):
    def mutate(m,r):
        if kind=='ATTACH':
            item=copy.deepcopy(at(r,'ATTACH'))
        elif kind=='DATA':
            item=copy.deepcopy(at(r,'DATA','04'))
        else:
            item={'event':kind}
        item['ms']=73400
        r['pair']['events'].append(item)
        stamp(r)
    return mutate


def stale(m,r):
    r['pair']['capture']=r['one02']['capture']


def stale_echo(m,r):
    for k in ('TX','RX'):
        at(r,k)['hex']=at(r,k,topology='one04')['hex']


def flag(k,v):
    return lambda m,r:r['pair'].update({k:v})


class Regression(unittest.TestCase):
    def test_good(self):
        result=S['check'](sim,True)
        self.assertEqual(result['kind'],'sim')
        self.assertTrue(result['consistent'])
        self.assertFalse(result['hardware_verified'] or result['release_authorized'])
        self.assertEqual(len(result['observations']),4)
        self.assertEqual(result['observations']['pair'],dict(window_ms=10000,first_ms=1010,echo_bytes=4,
            residual_abs_mv={'04':89,'02':90},peak_abs_mv=90,tail_ms=2040))
        # Control: event text may be identical on two different, fully bound captures.
        self.assertEqual(at(records,'DATA','04')['main'],at(records,'DATA','04','one04')['main'])
        # Shift every timestamp; the computed intervals must stay identical.
        r=copy.deepcopy(records)
        for rec in r.values():
            for e in rec['events']:
                e['ms']+=2**32
        self.assertEqual(S['validate'](*bundle(manifest,r),True),result)
        print('PASS golden + translated timeline, 8-bit seq wrap, exact overlap/quiet/voltage boundaries')

    def test_boundaries(self):
        with self.assertRaisesRegex(ValueError,'evidence class'):
            S['check'](sim)
        m,raw=bundle(manifest,records)
        raw['pair']+=b' '
        with self.assertRaisesRegex(ValueError,'digest'):
            S['validate'](m,raw,True)
        pristine=bundle(manifest,records)[1]
        m['traces']['pair']=m['traces']['one02']
        pristine['pair']=pristine['one02']
        with self.assertRaisesRegex(ValueError,'reused trace content'):
            S['validate'](m,pristine,True)
        with self.assertRaisesRegex(ValueError,'structured traces'):
            S['validate']({'schema':'y115-r1-first-article/1','result':'pass'},pristine,True)
        with self.assertRaisesRegex(ValueError,'duplicate JSON'):
            S['parse'](b'{"on":1,"on":0}')
        with self.assertRaisesRegex(ValueError,'non-finite'):
            S['parse'](b'{"ms":NaN}')
        print('PASS default rejects simulation, digest drift, reused raw file, form-only, duplicate key, NaN')

    def test_reject(self):
        cases=[
          ('O1','Only 1 ms of joint DATA',timing('DATA','04',11999),'insufficient simultaneous DATA'),
          ('O2','Enumeration before both stable',timing('ENUM',None,1500),'outside common window'),
          ('O3','Aliased single-board capture',stale,'reused capture'),
          ('O4a','Reattach after detach',add('ATTACH'),'duplicate event ATTACH'),
          ('O4b','DATA restored after OFF',add('DATA'),'wrong state order'),
          ('O5','Positive residual hidden by other board',event('RESIDUAL','04',mv=91),'out of range'),
          ('W01','1 ms short',timing('OPEN','04',11999),'insufficient simultaneous DATA'),
          ('W02','No overlap',timing('OPEN','04',1900),'OFF timing'),
          ('W03','Clock gap',add('GAP'),'unexpected event GAP'),
          ('W04','Clock changed',flag('clock','SIM-ANOTHER'),'trace binding clock'),
          ('W05','Capture incomplete',flag('continuous',False),'gate continuous'),
          ('W06','Payload after first OFF request',timing('RX',None,12005),'outside common window'),
          ('W07','Final read 1 ms early',timing('FINAL','04',15159),'final quiet interval'),
          ('W08','Removal before OFF',timing('DETACH',None,11950),'detach or tail'),
          ('W09','Duplicate index',event('ENUM',None,n=1),'event gap'),
          ('W10','Tied times',event('ENUM',None,ms=62010),'nonmonotonic'),
          ('W11','Manual overlap claim',flag('span',10000),'wrong fields'),
          ('B01','Misbound endpoint',event('ENUM',None,endpoint='SIM-Other'),'wrong event endpoint'),
          ('B02','Different port',event('DATA','02',port='SIM-Other'),'control identity'),
          ('B03','USB serial swapped',event('DATA','02',serial='Y115-R1-02'),'control identity'),
          ('B04','Changed boot',event('OFF','04',boot='OTHER'),'restart or changed AUX job'),
          ('B05','Wrong image',lambda m,r:m['boards']['02'].update(image_sha256='0'*64),'unit/image mismatch'),
          ('B06','Shared host path',lambda m,r:m['boards']['02'].update(port=m['boards']['04']['port']),'duplicate board'),
          ('B07','Wrong route',flag('topology','one04'),'trace topology'),
          ('B08','Control endpoint substituted',lambda m,r:m.update(endpoint='1A86:5722'),'CTL is not'),
          ('B09','Wrong capture source',flag('kind','field'),'trace binding kind'),
          ('B10','Second business source',flag('one_source',False),'gate one_source'),
          ('B11','J3 connected',flag('j3_empty',False),'gate j3_empty'),
          ('B12','AUX target attached',flag('aux_unloaded',False),'gate aux_unloaded'),
          ('B13','Wrong OFF port',event('OPEN','04',port='SIM-Other'),'wrong OFF target'),
          ('C01','ERR SAVE',event('OFF','02',main='ERR SAVE'),'bad STATUS'),
          ('C02','Old route persisted',edit('FINAL','04','main','saved=OFF','saved=DATA'),'main not stable'),
          ('C03','AUX still active at OFF',edit('OFF','04','aux1','on=0','on=1'),'AUX1 active'),
          ('C04','Sequence in a low gap',edit('FINAL','02','aux2','step=0 total=0','step=2 total=3'),'AUX2 active'),
          ('C05','Job changed while idle',edit('OFF','04','aux2','job=7','job=9'),'changed AUX job'),
          ('C06','Reported AUX high',edit('FINAL','04','main','aux1=0','aux1=1'),'auxiliary activity'),
          ('C07','Stale seq',edit('DATA','02','main','seq=1','seq=254'),'stale or skipped'),
          ('C08','Main says DATA at final OFF',edit('FINAL','04','main','mode=OFF','mode=DATA'),'main not stable'),
          ('C09','Extra unobserved cycle',edit('FINAL','02','main','seq=4','seq=10'),'stale or skipped'),
          ('C10','Link reset',edit('FINAL','04','main','reason=1','reason=3'),'reset or fault'),
          ('C11','Acknowledgement only',event('DATA','04',main='OK DATA target=DATA'),'bad STATUS'),
          ('C12','Auxiliary in progress',edit('DATA','04','aux1','left_ms=0','left_ms=15'),'AUX1 active'),
          ('C13','Duplicate STATUS key',edit('PRE','04','main','busy=0','busy=1 busy=0'),'duplicate reply'),
          ('C14','Inverted AUX selector',edit('DATA','04','aux2','AUX2','AUX1'),'bad AUX2'),
          ('C15','Other firmware protocol',edit('PRE','04','main','busy=0','busy=0 locked=0'),'unexpected lock field'),
          ('P01','Echo changed',event('RX',None,hex='feed3201'),'echo mismatch'),
          ('P02','Replayed challenge',stale_echo,'replayed challenge'),
          ('P03','Too early residual',timing('RESIDUAL','04',13249),'sample time'),
          ('P04','Large negative residual',event('RESIDUAL','02',mv=-91),'out of range'),
          ('P05','Boolean voltage',event('RESIDUAL','04',mv=False),'integer out of range'),
          ('P06','False positive status used as evidence',add('PASS'),'unexpected event PASS')
        ]
        for cid,description,mutate,why in cases:
            with self.subTest(cid=cid):
                r=copy.deepcopy(records)
                m=copy.deepcopy(manifest)
                mutate(m,r)
                with self.assertRaisesRegex(ValueError,why):
                    S['validate'](*bundle(m,r),True)
                print('REJECT',cid,description,'|',why)
        print('Targeted counterexamples:',len(cases))

    def test_relabelled_simulation(self):
        m, r = copy.deepcopy(manifest), copy.deepcopy(records)
        # Relabel every capture and top-level identity. Nested SIM identifiers must still fail.
        for entry in [m, *r.values()]:
            entry['kind'] = 'field'
            for key in ('run', 'clock', 'host', 'endpoint'):
                entry[key] = entry[key].removeprefix('SIM-')
        with self.assertRaisesRegex(ValueError, 'synthetic placeholder'):
            S['validate'](*bundle(m, r))

    def test_deletions(self):
        count=0
        for route,original in records.items():
            for n,event_row in enumerate(original['events']):
                r=copy.deepcopy(records)
                del r[route]['events'][n]
                stamp(r)
                with self.assertRaises(ValueError):
                    S['validate'](*bundle(manifest,r),True)
                count+=1
                for k in event_row:
                    r=copy.deepcopy(records)
                    del r[route]['events'][n][k]
                    with self.assertRaises(ValueError):
                        S['validate'](*bundle(manifest,r),True)
                    count+=1
        print('Every event and event field removed individually:',count)


if __name__=='__main__':
    unittest.main(verbosity=2,buffer=False)
