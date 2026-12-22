"""The test cases of the .rb2mod installer: what lies in a game folder before the start.
make(root, case) fills root/Modloader and root/content; `cases` maps a name to {path: writer}."""
import sys,os,json,zipfile,struct
def man(**k): return json.dumps({"format":"rb2mod","format_version":1,"name":"N",**k})
def ch(i,**k): return json.dumps({"schema_version":1,"id":i,"name":"C%d"%i,**k})
C="Characters/300_A/character.json"
def pack(files,manifest=man()):
    def make(p):
        with zipfile.ZipFile(p,"w",zipfile.ZIP_DEFLATED) as z:
            if manifest is not None: z.writestr("rb2mod.json",manifest)
            for n,v in files:
                i=zipfile.ZipInfo(n); i.compress_type=zipfile.ZIP_STORED if n.endswith("png") else zipfile.ZIP_DEFLATED; z.writestr(i,v)
    return make
def raw(b): return lambda p: open(p,"wb").write(b)
def cut(f,n):
    def make(p): f(p); d=open(p,"rb").read(); open(p,"wb").write(d[:n] if n>0 else d[:n])
    return make
def flip(f,at):
    def make(p):
        f(p); d=bytearray(open(p,"rb").read()); d[at]^=0xff; open(p,"wb").write(d)
    return make
def one(name): return {"Mods/a.rb2mod":pack([(C,ch(300)),(name,"x")])}
A=pack([(C,ch(300)),("Characters/300_A/content/a.txt","aaa"*50)])
cases={"plain":{"Mods/a.rb2mod":A},"none":{},"top":{"b.rb2mod":A},
"both":{"b.rb2mod":A,"Mods/c.rb2mod":pack([("Characters/301_B/character.json",ch(301))])},
"samename":{"a.rb2mod":A,"Mods/a.rb2mod":A},"samecase":{"A.rb2mod":A,"Mods/a.rb2mod":A},
"sameid":{"Mods/a.rb2mod":A,"Mods/b.rb2mod":pack([("Characters/300_B/character.json",ch(300))])},
"samefolder":{"Mods/a.rb2mod":A,"Mods/b.rb2mod":A},
"sameidjson":{"Mods/a.rb2mod":A,"Mods/b.rb2mod":pack([("Characters/301_B/character.json",ch(300))])},
"badid":{"Mods/a.rb2mod":pack([("Characters/300_A/character.json",ch(7))])},
"badjson":{"Mods/a.rb2mod":pack([(C,"{nope")])},"nocharjson":{"Mods/a.rb2mod":pack([("Characters/300_A/x.txt","x")])},
"oddfolder":{"Mods/a.rb2mod":pack([("Characters/Goku/character.json",ch(300))])},
"twochars":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/301_B/character.json",ch(301))])},
"installed":{"Mods/a.rb2mod":A,"Characters/300_Z/character.json":raw(ch(300).encode())},
"installedfolder":{"Mods/a.rb2mod":A,"Characters/300_A/character.json":raw(ch(300).encode())},
"installedjson":{"Mods/a.rb2mod":A,"Characters/305_Z/character.json":raw(ch(300).encode())},
"rb1":{"Mods/a.rb2mod":A,"../content/rb1/characters/300_R/character.json":raw(ch(300).encode()),"../content/rb1/characters/310_R/character.json":raw(ch(310).encode())},
"rb1only":{"../content/rb1/characters/310_R/character.json":raw(ch(310).encode())},
"rb1maps":{"../content/rb1/maps/maps.tsv":raw(b"slot_id\tbase_stage_id\tdirectory\tdisplay_name\timport_mode\n")},
"notzip":{"Mods/a.rb2mod":raw(b"hello world, no zip")},"empty":{"Mods/a.rb2mod":raw(b"")},
"tiny":{"Mods/a.rb2mod":raw(b"PK")},
"cut":{"Mods/a.rb2mod":cut(A,-10)},"cuthalf":{"Mods/a.rb2mod":cut(A,120)},"flip":{"Mods/a.rb2mod":flip(A,175)},"flip2":{"Mods/a.rb2mod":flip(A,250)},"fliplate":{"Mods/a.rb2mod":flip(A,300)},
"nomanifest":{"Mods/a.rb2mod":pack([(C,ch(300))],None)},"emptymanifest":{"Mods/a.rb2mod":pack([(C,ch(300))],"")},
"oddformat":{"Mods/a.rb2mod":pack([(C,ch(300))],'{"format":"zip"}')},"anyformat":{"Mods/a.rb2mod":pack([(C,ch(300))],'garbage "rb2mod" garbage')},
"newversion":{"Mods/a.rb2mod":pack([(C,ch(300))],man(format_version=9))},
"nothing":{"Mods/a.rb2mod":pack([("readme.txt","x")])},"empty2":{"Mods/a.rb2mod":pack([])},"charsonly":{"Mods/a.rb2mod":pack([("Characters/x.txt","x")])},
"maps":{"Mods/a.rb2mod":pack([("Maps/001_X/a.txt","x"),("Maps/maps.tsv","slot_id\n")])},"mapsonlytsv":{"Mods/a.rb2mod":pack([("Maps/maps.tsv","slot_id\n")])},"mapslower":{"Mods/a.rb2mod":pack([("maps/001_X/a.txt","x")])},
"overrides":{"Mods/a.rb2mod":pack([("Overrides/content/a.txt","x")])},"props":{"Mods/a.rb2mod":pack([(C,ch(300)),("Props/a/b.txt","x")])},
"extra":{"Mods/a.rb2mod":pack([(C,ch(300)),("readme.txt","x"),("docs/a.txt","x"),("preview.png","p"),("preview.jpg","p")])},
"lower":{"Mods/a.rb2mod":pack([("characters/300_A/character.json",ch(300))])},"backslash":{"Mods/a.rb2mod":pack([("Characters\\300_A\\character.json",ch(300))])},
"dirs":{"Mods/a.rb2mod":pack([("Characters/",""),("Characters/300_A/",""),(C,ch(300)),("Characters/300_A/emptydir/","")])},
"twice":{"Mods/a.rb2mod":pack([(C,ch(300)),(C,ch(301))])},"twicecase":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/300_A/X.txt","1"),("Characters/300_A/x.txt","2")])},
"filedir":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/300_A/a","1"),("Characters/300_A/a/b","2")])},
"unicode":{"Mods/b\u00e9\u00dc\u5b57.rb2mod":pack([(C,ch(300)),("Characters/300_A/\u00e9\u5b57.txt","x")])},"spaces":{"Mods/a b (1).v2.rb2mod":A},"upperext":{"Mods/a.RB2MOD":A},"dot":{"Mods/.rb2mod":A,"Mods/a..rb2mod":A,"Mods/ .rb2mod":A},"quote":{"Mods/a'b&c.rb2mod":A},
"subdir":{"Mods/sub/a.rb2mod":A},"direxts":{"Mods/a.rb2mod/x.txt":raw(b"x")},
"overlong":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/300_A/"+"y"*200+".txt","x")])},"overlong2":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/300_A/"+"/".join(["y"*60]*4)+".txt","x")])},
"many":{"Mods/m%d.rb2mod"%i:pack([("Characters/%d_M/character.json"%(300+i),ch(300+i))]) for i in range(12)},
"sealed":{"Mods/a.rb2mod":raw(b"RB2MSEAL\1"+b"\0"*60)},"sealedshort":{"Mods/a.rb2mod":raw(b"RB2MSEAL")},
"trailing":{"Mods/a.rb2mod":lambda p:(A(p),open(p,"ab").write(b"junk"*5))},"leading":{"Mods/a.rb2mod":lambda p:(A(p),(lambda d:open(p,"wb").write(b"junkjunk"+d))(open(p,"rb").read()))},
"links":{"Mods/a.rb2mod":A,"Cache/Rb2Mods/old/x.txt":raw(b"x"),"Cache/Rb2Mods/old2/rb2mod_cache.txt":raw(b"rb2mod-cache 1\n"),"Cache/Rb2Mods/file.txt":raw(b"x"),"Cache/Rb2Mods/b.unpacking/x":raw(b"x")},
"stale":{"Mods/a.rb2mod":A,"Cache/Rb2Mods/a/rb2mod_cache.txt":raw(b"rb2mod-cache 1\nsize 5\n"),"Cache/Rb2Mods/a/junk.txt":raw(b"x"),"Cache/Rb2Mods/a.unpacking/x":raw(b"x")},
"foreign":{"Mods/a.rb2mod":A,"Cache/Rb2Mods/a/junk.txt":raw(b"x")},
}
for i,n in enumerate(["../x.txt","Characters/../x.txt","Characters/300_A/../../../x","/abs.txt","C:/x.txt","Characters/300_A/a:b.txt","Characters/300_A/./x.txt","Characters/300_A//x.txt","Characters/300_A/x.txt.","Characters/300_A/x ","Characters/300_A/CON","Characters/300_A/nul.txt","Characters/300_A/com1.a","Characters/300_A/com10","Characters/300_A/a*b","Characters/300_A/a?b",'Characters/300_A/a"b',"Characters/300_A/a|b","Characters/300_A/a<b","Characters/300_A/a\x01b","Characters/300_A/\x7f","Characters/300_A/x.exe","Characters/300_A/x.DLL","Characters/300_A/x.dll.txt","tool.exe","Characters/300_A/... ","Characters/300_A/ x","Characters/300_A/.hidden","Characters\\300_A\\..\\x","Characters/300_A/CONIN$","Characters/300_A/lpt9","Characters/300_A/com0","Characters/300_A/con .txt","Characters/300_A/COM\u00b9","Characters/300_A/aux.dir/x.txt","rb2mod_cache.txt","Characters/300_A/rb2mod_cache.txt"]+["Characters/300_A/x."+e for e in "bat cmd ps1 vbs js msi com scr lnk reg pif jar hta cpl sys ocx vbe jse wsf wsh psm1 msp sh py url inf asi cs so dylib application gadget msc ws ax drv efi".split()]): cases["name%02d"%i]=one(n)
def many(*p): return {k:v for q in p for k,v in q.items()}
def store(*fs,**kw):
    """A ZIP written by hand: (name, data, options) with wrong or rare fields."""
    import zlib
    def make(p):
        out=b"";cd=b""
        for n,data,o in fs:
            n=n if isinstance(n,bytes) else n.encode(); m=o.get("method",0); body=o.get("body",data); crc=o.get("crc",zlib.crc32(data)); cs,us=o.get("cs",len(body)),o.get("us",len(data)); fl=o.get("flags",0)
            at=len(out); ex=o.get("extra",b"")
            out+=o.get("lsig",b"PK\3\4")+struct.pack("<HHHHHIIIHH",20,fl,m,0,0,crc,cs&0xffffffff,us&0xffffffff,len(n),0)+n+body
            cd+=o.get("csig",b"PK\1\2")+struct.pack("<HHHHHHIIIHHHHHII",20,20,fl,m,0,0,crc,cs&0xffffffff,us&0xffffffff,len(n),len(ex),0,o.get("disk",0),0,0,o.get("at",at)&0xffffffff)+n+ex
        z64=b""
        if kw.get("zip64"): z64=struct.pack("<4sQHHIIQQQQ",b"PK\6\6",44,45,45,0,0,len(fs),len(fs),len(cd),len(out))+struct.pack("<4sIQI",b"PK\6\7",0,len(out)+len(cd),1)
        end=struct.pack("<4sHHHHIIH",b"PK\5\6",kw.get("disk",0),0,len(fs),0xffff if kw.get("m64") or z64 else kw.get("count",len(fs)),kw.get("cdsize",len(cd)),kw.get("cdat",len(out)),len(kw.get("comment",b"")))+kw.get("comment",b"")
        open(p,"wb").write(out+cd+z64+end)
    return make
import zlib as Z
def df(b,l=9,s=0): c=Z.compressobj(l,8,-15,9,s); return c.compress(b)+c.flush()
M=("rb2mod.json",man().encode(),{}); H=(C,ch(300).encode(),{}); X="Characters/300_A/x.bin"; big=bytes((i*i>>3)&255 for i in range(70000)); text=b"the quick brown fox "*900
def z(*f,**k): return {"Mods/a.rb2mod":store(M,H,*f,**k)}
A2=("Characters/300_B/character.json",ch(300))
cases.update({
"order":{"c.rb2mod":pack([(C,ch(300))]),"Mods/b.rb2mod":pack([A2])},"orderz":{"z.rb2mod":pack([(C,ch(300))]),"Mods/b.rb2mod":pack([A2])},"rb1gap":{"Mods/a.rb2mod":A,"../content/rb1/characters/301_R/character.json":raw(b"{}")},"dupdirs":{"Mods/a.rb2mod":store(M,H,("Characters/300_\u00e9/\u00e9.txt","x".encode(),{"flags":2048}))},"ordercase":{"Mods/B.rb2mod":pack([(C,ch(300))]),"Mods/a.rb2mod":pack([A2])},"order_":{"Mods/a_b.rb2mod":pack([(C,ch(300))]),"Mods/aB.rb2mod":pack([A2]),"Mods/a c.rb2mod":pack([A2])},
"rejectedold":{"Mods/a.rb2mod":raw(b"broken"),"Cache/Rb2Mods/a/rb2mod_cache.txt":raw(b"x"),"Cache/Rb2Mods/a/Characters/300_A/character.json":raw(b"{}")},
"rejectedold2":{"Mods/a.rb2mod":raw(b"broken"),"Cache/Rb2Mods/a/Characters/300_A/character.json":raw(b"{}")},
"rb1both":{"Characters/300_Z/character.json":raw(b"{}"),"../content/rb1/characters/300_R/character.json":raw(b"{}")},"rb1folder":{"Characters/300_r/character.json":raw(b"{}"),"../content/rb1/characters/300_R/character.json":raw(b"{}")},
"rb1three":{"Mods/a.rb2mod":A,"Characters/300_Z/character.json":raw(b"{}"),"../content/rb1/characters/300_R/character.json":raw(b"{}")},
"rb1noid":{"../content/rb1/characters/Goku/character.json":raw(b"{}"),"Characters/goku/character.json":raw(b"{}"),"Mods/a.rb2mod":pack([("Characters/GOKU/character.json","{}")])},
"rb1dup":{"../content/rb1/characters/300_A/character.json":raw(b"{}"),"../content/rb1/characters/300_B/character.json":raw(b"{}")},
"twochars_sameid":{"Mods/a.rb2mod":pack([(C,ch(300)),A2])},"foldercase":{"Mods/a.rb2mod":A,"Mods/b.rb2mod":pack([("Characters/300_a/x","x")])},
"filecase":{"Mods/a.rb2mod":pack([("Characters/file.txt","x"),(C,ch(300))])},"mapfile":{"Mods/a.rb2mod":pack([("Maps/x","x")])},
"loosecache":{"Cache/Rb2Mods/.x/a":raw(b"x"),"Cache/Rb2Mods/.unpacking/a":raw(b"x"),"Cache/Rb2Mods/zz/rb2mod_cache.txt/x":raw(b"x")},
"longname":{"Mods/"+"n"*120+".rb2mod":A},"longpath":{"Mods/"+"n"*110+".rb2mod":pack([(C,ch(300)),("Characters/300_A/"+"y"*90,"x")])},"nameslong":{"Mods/a.rb2mod":pack([(C,ch(300)),("Characters/300_A/"+"/".join(["y"*200]*6),"x")])},
"z_ok":z((X,big,{})),"z_deflate":z((X,big,{"method":8,"body":df(big)})),"z_fixed":z((X,text,{"method":8,"body":df(text,9,4)})),"z_storedblock":z((X,big,{"method":8,"body":df(big,0)})),"z_text":z((X,text,{"method":8,"body":df(text)})),"z_empty":z((X,b"",{"method":8,"body":df(b"")})),
"z_method":z((X,b"x",{"method":12})),"z_crypt":z((X,b"x",{"flags":1})),"z_sizes":z((X,b"abc",{"us":5})),"z_crc":z((X,b"abc",{"crc":1})),"z_lsig":z((X,b"abc",{"lsig":b"PK\0\0"})),"z_csig":z((X,b"abc",{"csig":b"PK\0\0"})),"z_at":z((X,b"abc",{"at":999999})),"z_range":z((X,b"abc",{"cs":99999,"us":99999})),"z_disk":z((X,b"abc",{"disk":1})),
"z_short":z((X,big,{"method":8,"body":df(big)[:100]})),"z_more":z((X,b"abc",{"method":8,"body":df(b"abcdef")})),"z_less":z((X,b"abcdefgh",{"method":8,"body":df(b"abcdef")})),"z_type3":z((X,b"abc",{"method":8,"body":b"\x07aaaa"})),"z_storlen":z((X,b"abc",{"method":8,"body":b"\x01\3\0\0\0abc"})),"z_codes":z((X,b"abc",{"method":8,"body":b"\xfd\xff\xff\xff\xff\xff\xff\xff\xff\xff"})),"z_codes2":z((X,b"abc",{"method":8,"body":b"\x05\x00\x00\x00\x00\x00\x00\x00\x00\x00"})),"z_dist":z((X,b"abc",{"method":8,"body":bytes([0x03|0x00,0x02,0x00,0x00])})),"z_dist2":z((X,b"abcabc",{"method":8,"body":b"\x4b\x04\x7a\x00\x00"})),"z_trail":z((X,b"abcdef",{"method":8,"body":df(b"abcdef")+b"zz"})),
"z_comment":z(comment=b"hello"),"z_count":z(count=1),"z_count2":z(count=9),"z_cdat":z(cdat=5),"z_cdat2":z(cdat=10**8),"z_enddisk":z(disk=1),"z_64":z(zip64=1),"z_64missing":z(m64=1),"z_64extra":z((X,b"abc",{"us":0xffffffff,"cs":0xffffffff,"extra":struct.pack("<HHQQ",1,16,3,3)})),"z_huge":z((X,b"abc",{"us":0xffffffff,"cs":3,"method":8,"extra":struct.pack("<HHQ",1,8,17<<30)})),"z_big":z((X,b"abc",{"us":2<<30,"cs":3,"method":8})),
"z_manifestbig":{"Mods/a.rb2mod":store(("rb2mod.json",b"x",{"us":0x50000000,"cs":1,"method":8}),H)},"z_manifestcrc":{"Mods/a.rb2mod":store(("rb2mod.json",b"x",{"crc":1}),H)},"z_manifestlate":{"Mods/a.rb2mod":store(H,M)},"z_manifesttwice":{"Mods/a.rb2mod":store(("rb2mod.json",b"no",{}),M,H)},"z_manifestcase":{"Mods/a.rb2mod":store(("RB2MOD.json",man().encode(),{}),H)},
"z_badutf":z((b"Characters/300_A/\xff\xfe.txt",b"x",{})),"z_noname":z((b"",b"x",{})),"z_dirdata":z(("Characters/300_A/d/",b"xx",{})),"z_longname":z(("Characters/300_A/"+"a/"*510,b"",{})),"z_dirbad":z(("Characters/../",b"",{})),
})
for i,n in enumerate(["Characters/300_A/com\u00b2.x","Characters/300_A/COM","Characters/300_A/lpt","Characters/300_A/PRN.x.y","Characters/300_A/a&b;c%d'e","Maps/x.exe","Characters/x.exe","rb2mod.json/x","preview.png/x","PREVIEW.PNG","Characters","Maps"]): cases["name2%02d"%i]=one(n)

def make(root,case):
    for n,f in cases[case].items():
        p=os.path.normpath(os.path.join(root,"Modloader",n)); os.makedirs(os.path.dirname(p),exist_ok=True); f(p)
