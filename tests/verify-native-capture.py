"""Opt-in actual miniaudio transport contract, never opens a default input."""
import array,json,math,os,struct,subprocess,sys,threading,time
helper=sys.argv[1]
def run(*args):
    return subprocess.run([helper,*args],stdin=subprocess.DEVNULL,capture_output=True,timeout=8)
assert run('--capture','').returncode!=0
assert run('--capture','hyperdsp-absent-capture-device').returncode!=0
listing=run('--list-inputs')
if listing.returncode==0:
    devices=json.loads(listing.stdout)
    assert len({d['id'] for d in devices})==len(devices)
    assert all(d['id'] and d['name'] for d in devices)
else:
    assert b'Usage:' not in listing.stderr, 'Missing capture enumeration command'
    assert not os.getenv('HYPERDSP_CAPTURE_TEST_SINK'),listing.stderr
sink=os.getenv('HYPERDSP_CAPTURE_TEST_SINK')
if sink:
    assert any(d['id']==sink+'.monitor' for d in devices),devices
    child=subprocess.Popen([helper,'--capture',sink+'.monitor'],stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    packets=[]
    errors=[]
    def receive():
        try:read_packets()
        except BaseException as e:errors.append(e)
    def read_packets():
        assert child.stdout.read(8)==b'MQRPCM1\n'
        while True:
            header=child.stdout.read(8)
            if not header:break
            if len(header)!=8:break
            n,gap=struct.unpack('<II',header)
            assert 0<n<=3200 and n%2==0 and gap in (0,1)
            raw=child.stdout.read(n)
            if len(raw)!=n:break
            packets.append((raw,gap))
    thread=threading.Thread(target=receive);thread.start()
    try:
        time.sleep(.4)
        tone=b''.join(struct.pack('<h',int(4000*math.sin(2*math.pi*440*i/16000))) for i in range(16000))
        played=subprocess.run([helper,'--play',sink,'16000','1'],input=tone,capture_output=True,timeout=8)
        assert played.returncode==0,played.stderr
        time.sleep(.2)
    finally:
        child.terminate();child.wait(timeout=5);thread.join(timeout=5)
    assert not thread.is_alive() and not errors,errors
    x=array.array('h',b''.join(b for b,g in packets if not g))
    assert len(x)>16000 and max(map(abs,x),default=0)>2000
    assert len(packets)>5
    print('NATIVE_CAPTURE_REAL_PASS',len(x),'samples',len(packets),'blocks')
print('NATIVE_CAPTURE_CONTRACT_PASS')
