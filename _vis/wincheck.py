import subprocess,time,os,sys,ctypes as ct
u=ct.windll.user32
def titles(pid):
    out=[]
    @ct.WINFUNCTYPE(ct.c_int,ct.c_void_p,ct.c_void_p)
    def cb(h,l):
        p=ct.c_ulong(); u.GetWindowThreadProcessId(ct.c_void_p(h),ct.byref(p))
        if p.value==pid and u.IsWindowVisible(ct.c_void_p(h)):
            b=ct.create_unicode_buffer(256); u.GetWindowTextW(ct.c_void_p(h),b,256); out.append(b.value)
        return 1
    u.EnumWindows(cb,0); return out
rundir,wad=sys.argv[1],sys.argv[2]
for m in sys.argv[3:]:
    p=subprocess.Popen([os.path.join(rundir,'zandronum.exe'),'-config','bench.ini','-iwad','doom2.wad','-file',wad,'-noautoload','-nosound','-nomouse','-window','-width','640','-height','360','+fullscreen','0','+vid_renderer','1','+map',m],cwd=rundir)
    time.sleep(int(os.environ.get("WAIT","10")))
    t=titles(p.pid)
    crashed=any('Fatal' in x or 'error' in x.lower() for x in t)
    print(os.path.basename(rundir),m,'CRASH' if crashed else ('running' if p.poll() is None else f'exited {p.poll()}'),t)
    if p.poll() is None: p.kill(); p.wait()
