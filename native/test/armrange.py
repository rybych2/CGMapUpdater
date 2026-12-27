import sys; sys.path.insert(0,sys.path[0]); from armrun import *
elf=sys.argv[1]; a=sym(elf,'afmt'); u=sym(elf,'u64_str'); bad=0
for val in (1,8561509,53509433,4294967295,4294967296+7,10**18):
    for mis in(0,1):
        e,buf,f,sp,_=call(elf,b'Range: bytes=%s-\r\n',0,mis); num=0x7f000600
        e.run(u,[val&M,val>>32,num]+[0]*10+[sp]); e.w(sp,4,0x5555); e.run(a,[buf,200,f,num]+[0]*9+[sp])
        b,o=e.at(buf); t=bytes(b[o:o+80]).split(b'\0')[0]; ok=t==b'Range: bytes=%d-\r\n'%val; bad+=not ok
        if val==8561509 or not ok: print('ok' if ok else 'ОШИБКА','сдвинут' if mis else 'выровнен',t)
print('ошибок:',bad,'из 12')
