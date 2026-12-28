#!/usr/bin/env python3
# Regenerates src/asm_pie.h and test/host/fixtures/pie_vectors.h from GNU as.
#   XTENSA_S3_BIN=<dir with xtensa-esp32s3-elf-as, -objcopy and -nm> ./gen_pie.py [instructions.txt]
# instructions.txt: one sample line per instruction (q, a and immediate
# operands are told apart by their first letter). For each operand bit the
# script assembles two lines that differ in that bit alone and records
# which instruction bit changed; immediates' ranges and steps come from
# trying every value from -4096 to 4096; two operands that as refuses as
# the same register ("multiple writes to the same register") are found by
# trying each pair. Then random operand sets are encoded both ways and
# must agree. An instruction is 3 or 4 bytes: its size is read from the
# object file (a label before each line).
import subprocess, tempfile, os, random, sys
T=os.environ.get('XTENSA_S3_BIN', os.path.expanduser('~/.espressif/tools/xtensa-esp-elf/esp-14.2.0_20240906/xtensa-esp-elf/bin'))+'/'
AS=T+'xtensa-esp32s3-elf-as'; OC=T+'xtensa-esp32s3-elf-objcopy'; NM=T+'xtensa-esp32s3-elf-nm'
HERE=os.path.dirname(os.path.abspath(__file__)); ROOT=os.path.join(HERE,'..','..')
W=tempfile.mkdtemp()
cache={}
def asm_many(lines):
    """assembles lines; returns for each (code, size in bytes), or None when as refuses it"""
    todo=[i for i,l in enumerate(lines) if l not in cache]
    if todo:
        src=os.path.join(W,'x.s'); obj=os.path.join(W,'x.o'); bn=os.path.join(W,'x.bin')
        # a label before each line and one after the last: their addresses give the sizes
        open(src,'w').write('.text\n'+''.join('pie_line_%d:\n%s\n'%(k,lines[i]) for k,i in enumerate(todo))+'pie_line_%d:\n'%len(todo))
        r=subprocess.run([AS,src,'-o',obj],capture_output=True,text=True)
        if r.returncode!=0:
            bad=set()
            for e in r.stderr.splitlines():
                p=e.split(':')
                if len(p)>2 and p[1].isdigit(): bad.add((int(p[1])-3)//2)
            assert bad,r.stderr
            good=[i for k,i in enumerate(todo) if k not in bad]
            for k,i in enumerate(todo):
                if k in bad: cache[lines[i]]=None
            if good: asm_many([lines[i] for i in good])
            return [cache[l] for l in lines]
        subprocess.run([OC,'-O','binary','-j','.text',obj,bn],check=True)
        b=open(bn,'rb').read()
        at={}
        for l in subprocess.run([NM,obj],capture_output=True,text=True,check=True).stdout.splitlines():
            p=l.split()
            if len(p)==3 and p[2].startswith('pie_line_'): at[int(p[2][9:])]=int(p[0],16)
        for k,i in enumerate(todo):
            size=at[k+1]-at[k]; assert size in (3,4),(lines[i],size)
            cache[lines[i]]=(int.from_bytes(b[at[k]:at[k]+size],'little'),size)
    return [cache[l] for l in lines]
def asm(l): return asm_many([l])[0]
def code(l):
    r=asm(l); return None if r is None else r[0]

def kinds(sample):
    ops=[o.strip() for o in sample.split(None,1)[1].split(',')] if ' ' in sample else []
    return [('q' if o[0]=='q' else 'a' if o[0]=='a' else 'i') for o in ops]

def line(m,vals): return m+(' '+','.join(vals) if vals else '')
def text(e,vals): return line(e['name'],[('q%d' if f['kind']=='q' else 'a%d' if f['kind']=='a' else '%d')%v for f,v in zip(e['fields'],vals)])

def probe_imm(m,ks,idx):
    def fill(v):
        # (the registers all different: some instructions refuse one twice)
        nq=iter(range(8)); na=iter(range(16))
        vals=['q%d'%next(nq) if k=='q' else 'a%d'%next(na) if k=='a' else '0' for k in ks]; vals[idx]=str(v); return line(m,vals)
    cand=list(range(-4096,4097))
    ok=asm_many([fill(v) for v in cand])
    acc=[v for v,c in zip(cand,ok) if c is not None]
    assert acc,(m,idx)
    mn,mx=min(acc),max(acc)
    pos=[v for v in acc if v>0]; step=min(pos) if pos else 1
    assert all((v-mn)%step==0 for v in acc) and len(acc)==(mx-mn)//step+1,(m,idx,mn,mx,step)
    return mn,mx,step

def derive(sample):
    m=sample.split()[0]; ks=kinds(sample)
    rng=[]
    for i,k in enumerate(ks):
        if k=='q': rng.append((0,7,1))
        elif k=='a': rng.append((0,15,1))
        else: rng.append(probe_imm(m,ks,i))
    def enc(vals): return code(line(m,[('q%d' if k=='q' else 'a%d' if k=='a' else '%d')%v for k,v in zip(ks,vals)]))
    def others(i,avoid):
        # values for the other operands: registers of a kind all different, none in avoid
        vals=[]; used={'q':set(avoid) if i>=0 and ks[i]=='q' else set(),'a':set(avoid) if i>=0 and ks[i]=='a' else set()}
        for j,k in enumerate(ks):
            if j==i: vals.append(None); continue
            if k=='i':
                r=rng[j]; vals.append(0 if r[0]<=0<=r[1] else r[0]); continue
            v=next(x for x in range(rng[j][0],rng[j][1]+1) if x not in used[k]); used[k].add(v); vals.append(v)
        return vals
    fields=[]; bases=[]
    for i,(mn,mx,st) in enumerate(rng):
        bias=0 if mn<=0<=mx else mn
        nb=0
        while bias+st*(1<<nb)<=mx: nb+=1
        if mn<0: nb+=1
        pos=[]
        for k in range(nb):
            found=None
            for x in range(1<<nb):
                if not (x>>k&1): continue
                xs=[x,x^(1<<k)]
                vv=[]
                for y in xs:
                    v=bias+st*(y if not (mn<0 and y>>(nb-1)&1) else y-(1<<nb))
                    vv.append(v)
                if not all(mn<=v<=mx for v in vv): continue
                o=others(i,vv if ks[i]!='i' else [])
                c=[]
                for v in vv:
                    t=list(o); t[i]=v; c.append(enc(t))
                if None in c: continue
                d=c[0]^c[1]; assert bin(d).count('1')==1,(sample,i,k,vv,hex(d)); found=d.bit_length()-1; bases.append((o,i,vv[1],c[1])); break
            assert found is not None,(sample,i,k)
            pos.append(found)
        assert len(pos)<=8,(sample,i,pos)
        fields.append(dict(kind=ks[i],min=mn,max=mx,step=st,bias=bias,pos=pos))
    e=dict(name=m,fields=fields,base=0)
    # base opcode: any accepted encoding minus its fields
    o,i,v,c=bases[0] if bases else (others(-1,[]),None,None,enc([]))
    t=list(o)
    if i is not None: t[i]=v
    e['base']=c^encode(e,t)
    e['size']=asm(text(e,t))[1]
    # the pairs of operands that cannot be the same register
    e['distinct']=[]
    for i in range(len(ks)):
        for j in range(i+1,len(ks)):
            if ks[i]!=ks[j] or ks[i]=='i': continue
            t=others(-1,[]); t[j]=t[i]
            # (the others must still differ from it: take them again around the pair)
            used={t[i]}; 
            for n,k in enumerate(ks):
                if n in (i,j) or k!=ks[i]: continue
                t[n]=next(x for x in range(rng[n][0],rng[n][1]+1) if x not in used); used.add(t[n])
            if enc(t) is None: e['distinct'].append((i,j))
    return e

def encode(e,vals):
    c=e['base']
    for f,v in zip(e['fields'],vals):
        x=((v-f['bias'])//f['step'])&((1<<len(f['pos']))-1)
        for k,p in enumerate(f['pos']):
            if x>>k&1: c|=1<<p
    return c

samples=[l.strip() for l in open(sys.argv[1] if len(sys.argv)>1 else os.path.join(HERE,'instructions.txt')) if l.strip() and not l.startswith('#')]
table=[derive(s) for s in samples]
# verify against as: random operands
random.seed(1); vec=[]; refused=0
for e in table:
    n=0
    while n<40:
        vals=[f['min']+f['step']*random.randint(0,(f['max']-f['min'])//f['step']) for f in e['fields']]
        l=text(e,vals); r=asm(l)
        if any(vals[i]==vals[j] for i,j in e['distinct']):
            # as must refuse what the table says it refuses
            assert r is None,(l,'accepted by as')
            refused+=1; continue
        assert r is not None,(l,'refused by as')
        assert r==(encode(e,vals),e['size']),(l,hex(r[0]),hex(encode(e,vals)))
        vec.append((l,r[0],r[1])); n+=1
for e in table: print('%-30s %d bytes %0*x %s%s'%(e['name'],e['size'],e['size']*2,e['base'],' '.join('%s[%d..%d/%d]@%s'%(f['kind'],f['min'],f['max'],f['step'],f['pos']) for f in e['fields']),'  never the same: %s'%e['distinct'] if e['distinct'] else ''))
print(len(table),'instructions,',len(vec),'vectors verified;',refused,'lines with a register twice refused by as, as the table says')

HEAD="""#pragma once
#ifndef __ASM_PIE__
#define __ASM_PIE__
// The ESP32-S3's PIE (Processor Instruction Extensions): 128-bit q0-q7
// registers, every mnemonic starting with ee. Generated from GNU as
// (xtensa-esp32s3-elf-as, esp-14.2.0): each operand bit's position was
// found by assembling encodings that differ in that bit alone, the
// immediates' ranges and steps by trying every value, and the pairs of
// operands that cannot be the same register by trying each pair; %d random
// operand combinations then encoded exactly as as does. Fields are often
// split (q registers in bits 15, 20, 21; an immediate's sign in bit 22),
// hence a list of bit positions per operand. An instruction is 3 bytes,
// or 4 (those that compute and load or store at once, most of the FFT's).
#include <stdint.h>

enum
{
    PIE_Q = 0, // q0-q7
    PIE_A = 1, // a0-a15
    PIE_IMM = 2
};

struct PieField
{
    uint8_t kind;
    uint8_t nbits;
    uint8_t step; // the immediate is a multiple of it, stored divided
    int16_t min, max;
    uint8_t pos[8]; // bit k of the field goes to instruction bit pos[k]
};

#define PIE_MAX_OPERANDS 8

struct PieOp
{
    const char *name;
    uint32_t base;
    uint8_t nops;      // up to PIE_MAX_OPERANDS
    uint8_t size;      // bytes: 3 or 4
    uint16_t first;    // its operands: pieFields[first], pieFields[first + 1]...
    uint64_t distinct; // bit i * 8 + j (i < j): as refuses the same register as operands i and j
};

static const PieField pieFields[] = {
"""
MID="""};

static const PieOp pieOps[] = {
"""
TAIL="""};

static const PieOp *findPieOp(const char *name)
{
    for (unsigned i = 0; i < sizeof(pieOps) / sizeof(pieOps[0]); i++)
        if (strcmp(pieOps[i].name, name) == 0)
            return &pieOps[i];
    return NULL;
}

// The instruction for already checked operand values.
static uint32_t pieEncode(const PieOp *op, const int32_t *values)
{
    uint32_t code = op->base;
    for (int i = 0; i < op->nops; i++)
    {
        const PieField &f = pieFields[op->first + i];
        uint32_t x = (uint32_t)(values[i] / f.step) & ((1u << f.nbits) - 1);
        for (int k = 0; k < f.nbits; k++)
            if (x >> k & 1)
                code |= 1u << f.pos[k];
    }
    return code;
}

#endif
"""
frows=[]; orows=[]; first=0
for e in table:
    assert all(f['bias']==0 for f in e['fields']) and len(e['fields'])<=8
    for n,f in enumerate(e['fields']):
        pos=f['pos']+[0]*(8-len(f['pos']))
        frows.append('    {%s, %d, %d, %d, %d, {%s}},%s'%({'q':'PIE_Q','a':'PIE_A','i':'PIE_IMM'}[f['kind']],len(f['pos']),f['step'],f['min'],f['max'],', '.join(map(str,pos)),' // %d: %s'%(first,e['name']) if n==0 else ''))
    mask=0
    for i,j in e['distinct']: mask|=1<<(i*8+j)
    orows.append('    {"%s", 0x%0*x, %d, %d, %d, 0x%xull},'%(e['name'],e['size']*2,e['base'],len(e['fields']),e['size'],first,mask))
    first+=len(e['fields'])
open(os.path.join(ROOT,'src','asm_pie.h'),'w').write(HEAD%len(vec)+'\n'.join(frows)+'\n'+MID+'\n'.join(orows)+'\n'+TAIL)
import collections
per=collections.defaultdict(list)
for l,c,s in vec: per[l.split()[0]].append((c,s,l))
sel=[x for k in per for x in per[k][:8]]
out=['// ee.* lines and their encodings by GNU as (xtensa-esp32s3-elf-as,','// esp-14.2.0): 8 random operand sets per instruction of src/asm_pie.h,',
     '// each with its size in bytes (3 or 4).',
     '// Generated by tools/pie/gen_pie.py; see the "PIE instructions" test in test_parser.cpp.',
     'static const struct { uint32_t code; int size; const char *line; } pieVectors[] = {']
out+=['    {0x%0*x, %d, "%s"},'%(s*2,c,s,l) for c,s,l in sel]+['};']
open(os.path.join(ROOT,'test','host','fixtures','pie_vectors.h'),'w').write('\n'.join(out)+'\n')
