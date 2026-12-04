import socket,struct,sys
s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(("127.0.0.1",int(sys.argv[1]))); s.settimeout(150)
d,a=s.recvfrom(4000)
ver,ln,t,seq,dom=struct.unpack(">HHIII",d[:16]); print("hdr ver",ver,"len",ln,"actual",len(d),"seq",seq,"dom",hex(dom))
assert ver==10 and ln==len(d)
o=16; tmpl={}
def rdstr(b,o):
    n=b[o]; return b[o+1:o+1+n].decode(),o+1+n
while o<len(d):
    sid,sl=struct.unpack(">HH",d[o:o+4]); assert sl%4==0 and sl>=4, (sid,sl); body=d[o+4:o+sl]
    if sid in (2,3):
        tid,cnt=struct.unpack(">HH",body[:4]); p=4
        if sid==3: scope=struct.unpack(">H",body[p:p+2])[0]; p+=2
        fields=[]
        for i in range(cnt):
            fid,fl=struct.unpack(">HH",body[p:p+4]); p+=4; ent=None
            if fid&0x8000: ent=struct.unpack(">I",body[p:p+4])[0]; p+=4; fid&=0x7fff
            fields.append((fid,fl,ent))
        tmpl[tid]=fields; print("template set",sid,"tid",hex(tid),fields)
    else:
        f=tmpl[sid]; p=0; print("data set",hex(sid),"len",sl)
        while p<len(body) and len(body)-p>=4 or (p<len(body) and any(body[p:])):
            rec=[]
            for fid,fl,ent in f:
                if fl==0xffff: v,p=rdstr(body,p)
                else: v=int.from_bytes(body[p:p+fl],"big",signed=(fid==6)); p+=fl
                rec.append((fid,v))
            print("  rec",rec)
            if sid==0x50e2: break
            if len(body)-p<4 and not any(body[p:]): break
    o+=sl
print("OK parsed completely")
