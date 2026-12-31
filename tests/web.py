#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Use local WebKit and synthetic requests. --demo alone only builds a self-contained file."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse,base64,subprocess,sys

ROOT=Path(__file__).resolve().parents[1]
REMOTE=(ROOT/'main/index.html').read_text()
PAIR=(ROOT/'main/lan.html').read_text()
PICTURE='data:image/png;base64,'+base64.b64encode((ROOT/'main/coal.png').read_bytes()).decode()
MOCK=r"""
const synthetic={ap:'FUGUANG-DEMO',wifi:'off',hue:0,token:'demo',ip:'',ssid:'',lan:false};
const makeNetwork=(ssid,rssi,secure=true,supported=true)=>({ssid,rssi,secure,supported});
let networks=[makeNetwork('书房 Wi-Fi',-48),makeNetwork('Home_2.4G',-66),makeNetwork('露台',-80)];
let scanFailure=0,starts=0,checks=0;
function homeSample(){
  Object.assign(synthetic,{ssid:'家庭网络示例',ip:'192.0.2.8',wifi:'connected'});
}
const delay=ms=>new Promise(r=>setTimeout(r,ms));
const respond=(status,v)=>({ok:status===200,status,json:async()=>v});
let wait=20,fail='',active=0,overlap=false,actions=[],allow=false;
window.confirm=()=>allow;
window.fetch=async(url,options={})=>{
 if(active++)overlap=true;
 try{
  const path=url.slice(5),body=options.body&&JSON.parse(options.body);
  actions.push(path);
  if(!url.startsWith('/api/')||options.credentials!=='same-origin'||options.redirect!=='error')return respond(403,{error:'模拟拦截'});
  if(path!=='state'&&(options.method!=='POST'||options.headers['Content-Type']!=='application/json'||options.headers['X-FG-Token']!==synthetic.token))
    return respond(403,{error:'模拟拦截'});
  const snap={...synthetic},issue=fail;fail='';
  await delay(wait);
  if(issue==='offline')throw Error();
  if(issue==='fail')return respond(503,{error:'模拟保存失败'});
  if(issue==='bad')return respond(200,{});
  if(issue==='unpaired')return respond(401,{error:'请重新配对'});
  if(path==='state')return respond(200,snap);
  if(path==='scan'){
    if(synthetic.lan)return respond(403,{error:'仅限热点'});
    if(synthetic.wifi==='connecting')return respond(409,{error:'家庭 Wi-Fi 正在连接。'});
    if(scanFailure)return respond(scanFailure,{error:'暂时无法搜索，请刷新。'});
    if(JSON.stringify(body)==='{}'){starts++;return respond(200,{status:'scanning',networks:[]})}
    if(JSON.stringify(body)==='{"poll":true}'){checks++;return respond(200,{status:'ready',networks})}
    throw Error('payload');
  }
  if(path==='light'&&Number.isInteger(body.hue)&&Object.keys(body).length===1)synthetic.hue=body.hue;
  else if(path==='wifi'&&!synthetic.lan&&body.ssid&&body.password){
    Object.assign(synthetic,{ssid:body.ssid,ip:'',wifi:'connecting'});
  }else if(path==='forget'&&!synthetic.lan){
    Object.assign(synthetic,{ssid:'',ip:'',wifi:'off'});
  }else if(path==='logout'&&synthetic.lan)return respond(200,{ok:true});
  else throw Error();
  return respond(200,{...synthetic});
 }finally{active--}
};
"""
DEMO=r"""
window.confirm=()=>true;
$('ssid').readOnly=true;
$('password').readOnly=true;
$('password').placeholder='离线演示不接收密码';
$('ssid').placeholder='点下方按钮模拟配网';
$('connect').textContent='模拟连接家庭 Wi-Fi';
$('join').onsubmit=e=>{
 e.preventDefault();
 if(revision!==saved||locked||!online)return;
 const chosen=$('ssid').value;editing=false;homeSample();if(chosen)synthetic.ssid=chosen;
 render({...synthetic});
};
$('logout').textContent='模拟取消配对';
$('logout').onclick=()=>{synthetic.lan=false;render({...synthetic})};
$('demoMode').onclick=()=>{
 if(revision!==saved||locked||!online)return;
 if(!synthetic.lan)homeSample();
 synthetic.lan=!synthetic.lan;
 render({...synthetic});
};
"""
TEST=r"""
function expect(ok,name){if(!ok)throw Error(name)}
const drag=n=>{$('hue').value=n;$('hue').dispatchEvent(new Event('input'))};
const count=path=>actions.filter(p=>p===path).length;
async function ready(){
 for(let i=0;i<50&&(!online||!$('fish').naturalWidth);i++)await delay(35);
 expect(online&&$('fish').naturalWidth>50,'load');
 expect($('swatches').children.length===6&&$('swatches').children[0].getAttribute('aria-pressed')==='true','initial preset');
 expect(document.documentElement.scrollWidth<=innerWidth,'horizontal overflow');
}
async function exercise(){
 await ready();
 for(const b of $('swatches').children){
  b.click();
  expect(getComputedStyle($('fish')).filter.includes('hue-rotate('+b.dataset.hue+'deg)'),'swatch filter');
 }
 drag(359);await delay(350);
 expect(count('light')===1&&synthetic.hue===359&&revision===saved,'coalesced slider');
 $('reset').click();await delay(360);expect(synthetic.hue===0,'reset blue');
 wait=360;drag(45);await delay(285);drag(155);await delay(390);
 expect($('hue').value==='155','stale write');
 await delay(410);
 expect(synthetic.hue===155&&revision===saved&&!overlap,'newest wins');
 wait=280;poll();await delay(40);drag(238);await delay(270);
 expect($('hue').value==='238','stale read');
 await delay(330);expect(synthetic.hue===238,'save after poll');
 wait=20;fail='fail';drag(97);await delay(350);
 expect(issue==='save'&&!$('notice').hidden&&synthetic.hue===238,'flash error');
 $('retry').click();await delay(100);expect(synthetic.hue===97&&revision===saved,'retry');
 fail='offline';drag(90);await delay(350);let attempts=count('light');
 expect(!online&&$('hue').disabled&&issue==='offline','offline');
 $('retry').click();await delay(100);
 expect(online&&issue==='save'&&$('hue').value==='90'&&attempts===count('light'),'no automatic replay');
 $('retry').click();await delay(100);expect(synthetic.hue===90&&revision===saved&&!issue,'manual retry');
 $('toggle').click();expect(!$('join').hidden&&!$('config').hidden,'open form');
 await delay(850);expect(starts===1&&checks===1,'automatic scan');
 function join(name,pass){
  $('ssid').value=name;$('ssid').dispatchEvent(new Event('input'));
  $('password').value=pass;
  $('join').dispatchEvent(new Event('submit',{cancelable:true}));
 }
 join('测'.repeat(11),'demo-pass');join(synthetic.ap,'demo-pass');join('Mock','short');
 expect(!count('wifi'),'network validation');
 join('<x-test>','mock-entry');await delay(100);
 expect(count('wifi')===1&&synthetic.wifi==='connecting'&&!$('password').value,'network save');
 expect(!$('details').querySelector('x-test')&&$('details').textContent.includes('<x-test>'),'safe network name');
 $('forget').click();await delay(80);expect(!count('forget'),'cancel forget');
 allow=true;$('forget').click();await delay(110);expect(count('forget')===1&&!synthetic.ssid,'confirmed forget');
 synthetic.lan=true;homeSample();poll();await delay(110);
 expect($('join').hidden&&!$('logout').hidden&&!$('homeAddr').hidden&&$('address').textContent==='http://192.0.2.8/','LAN');
 join('Mock','mock-entry');await delay(60);expect(count('wifi')===1,'no LAN config writes');
 fail='bad';poll();await delay(120);expect(!online,'malformed state');
 poll();await delay(110);expect(online,'recovered');
 fail='unpaired';poll();await delay(100);
 expect(issue==='pair'&&!online,'session expired');
 expect(!overlap,'serialized');
}
"""
SCAN_TEST=r"""
async function scanCheck(){
 await ready();
 expect(!count('scan'),'no scan on first frame');
 networks.push(makeNetwork('<x-probe>',-55),makeNetwork('Z'.repeat(32),-68),
               makeNetwork('公开',-82,false,false),makeNetwork('企业',-50,true,false));
 $('toggle').click();
 expect($('refresh').disabled&&scanning,'scanning');
 $('refresh').click();
 drag(65);
 await delay(850);
 const rows=$('nearby').children;
 expect(starts===1&&checks===1&&rows.length===networks.length&&synthetic.hue===65&&!overlap,'auto scan alongside hue');
 expect(rows[2].textContent.includes('信号弱'),'weak signal');
 expect(!$('nearby').querySelector('x-probe')&&rows[3].textContent.includes('<x-probe>'),'escape');
 expect(rows[5].disabled&&rows[6].disabled,'unsupported disabled');
 expect(document.documentElement.scrollWidth<=innerWidth&&$('nearby').scrollWidth<=$('nearby').clientWidth,'network overflow');
 rows[3].click();expect($('ssid').value==='<x-probe>'&&rows[3].getAttribute('aria-pressed')==='true','selection');
 $('password').value='mock-pass';
 rows[0].click();expect(!$('password').value&&$('ssid').value===networks[0].ssid,'clear when changing');
 $('password').value='mock-pass';poll();await delay(100);
 expect($('ssid').value===networks[0].ssid&&$('password').value==='mock-pass','no poll overwrite');
 $('connect').click();await delay(110);
 expect(synthetic.ssid===networks[0].ssid&&synthetic.wifi==='connecting'&&$('refresh').disabled&&!$('password').value,'submit selection');
 expect(!document.querySelector('main').textContent.includes('mock-pass'),'credential visibility');
 synthetic.wifi='failed';synthetic.reason='请检查家庭 Wi-Fi 密码。';poll();await delay(100);
 expect($('details').textContent.includes(synthetic.reason)&&$('ssid').value===networks[0].ssid,'reason and retained name');
 for(const code of [409,429,503]){
  scanFailure=code;$('refresh').click();await delay(100);
  expect(!scanning&&!$('refresh').disabled&&online&&$('scanNote').textContent.includes('刷新')&&$('details').textContent.includes(synthetic.reason),'nonfatal scan '+code);
 }
 scanFailure=0;networks=[];$('refresh').click();await delay(840);
 expect(!$('nearby').children.length&&$('scanNote').textContent.includes('未搜到'),'empty list');
 const old=synthetic.ssid;
 $('refresh').click();
 $('password').value='mock-retry';$('connect').click();
 await delay(130);
 expect(synthetic.wifi==='connecting'&&synthetic.ssid===old&&count('wifi')===2&&!$('password').value,'retry without typing SSID');
 $('toggle').click();$('toggle').click();
 expect(!scanning&&$('refresh').disabled,'defer during connection');
 synthetic.wifi='failed';poll();await delay(120);
 expect(scanning,'deferred scan resumes');
 $('toggle').click();await delay(700);
 expect(!scanning&&!$('nearby').children.length,'closed');
 homeSample();synthetic.lan=true;poll();await delay(100);
 const n=count('scan');$('toggle').click();$('refresh').click();await delay(130);
 expect($('join').hidden&&count('scan')===n&&!overlap,'LAN no scan');
}
"""
PAIR_MOCK=r"""
let logged=false,attempts=0;
const delay=ms=>new Promise(r=>setTimeout(r,ms));
window.fetch=async(url,options)=>{
 if(options.credentials!=='same-origin')throw Error();
 if(url==='/api/state')return {ok:logged,status:logged?200:401,json:async()=>({token:'demo'})};
 if(url!=='/api/pair'||options.method!=='POST'||options.headers['Content-Type']!=='application/json')throw Error();
 attempts++;
 logged=options.body===JSON.stringify({pin:'12345678'});
 return {ok:logged,status:logged?200:403,json:async()=>({ok:logged})};
};
async function exercise(){
 await delay(100);
 if(document.documentElement.scrollWidth>innerWidth||$('pin').disabled||!$('note').textContent.includes('＋'))throw Error('prompt');
 $('pin').value='00000000';$('submit').click();await delay(120);
 if(attempts!==1||!$('note').classList.contains('bad'))throw Error('wrong PIN');
 $('pin').value='12345678';$('submit').click();await delay(160);
 if(!logged||!window.openedControl||attempts!==2)throw Error('LAN login');
}
"""
def render(script, mock=MOCK, pair=False):
    text=PAIR if pair else REMOTE
    return (text.replace("location.origin+'/'","'http://192.0.2.8/'").replace('/fish.png',PICTURE).replace("connect-src 'self'","connect-src 'none'")
            .replace("location.replace('/')","window.openedControl=true")
            .replace('<script>','<script>\n'+mock+'\n</script>\n<script>',1)
            .replace('</body>','<script>\n'+script+'\n</script></body>'))

def demo():
    text=render(DEMO)
    text=text.replace('<main>', '''<main><aside style="display:flex;justify-content:space-between;align-items:center;padding:7px 12px;margin-top:12px;background:#1b3049;border-radius:13px;color:#bedaff;font-size:13px"><span>离线演示 · 不连接设备</span><button id="demoMode" style="color:#a8edff">切换连接方式</button></aside>''')
    return (text.replace('id="password" type="password"','id="password" readonly type="text"')
            .replace('id="ssid" placeholder=', 'id="ssid" readonly placeholder=')
            .replace('已保存','已模拟保存'))
def run():
    p=argparse.ArgumentParser()
    p.add_argument('--demo',type=Path)
    p.add_argument('--shots',type=Path)
    args=p.parse_args()
    if args.demo:
        args.demo.write_text(demo())
        print('PASS standalone demo with synthetic in-memory API, disabled credential input and no external resources')
        if not args.shots:return
    if sys.platform!='darwin':sys.exit('UI regression requires macOS WebKit. Use --demo FILE for a portable offline demo.')
    with TemporaryDirectory() as t:
        t=Path(t)
        subprocess.run(['clang','-fobjc-arc','-framework','AppKit','-framework','WebKit',str(ROOT/'tests/web.m'),'-o',str(t/'web')],check=True)
        def check(label,text,w=390,h=820,shot=False):
            page=t/'fixture.html'
            page.write_text(text)
            out=str((args.shots/label).resolve()) if shot else '-'
            subprocess.run(['sandbox-exec','-p','(version 1) (allow default) (deny network*)',str(t/'web'),str(page),str(w),str(h),out],check=True)
            print('PASS',label, w,h,flush=True)
        end="""exercise().then(()=>document.documentElement.dataset.test='pass').catch(e=>document.documentElement.dataset.test=e.message)"""
        check('AP/LAN presets, debounced writes, delayed save/read, errors, retry, validation, session expiry',render(TEST+end),320)
        check('AP auto scan, safe SSID, signal, hue, errors, retry, LAN isolation',render(TEST+SCAN_TEST+end.replace('exercise()', 'scanCheck()')),320)
        check('LAN wrong + correct PIN',render(end,PAIR_MOCK,True))
        demo_test="""(async()=>{await ready();expect($('password').readOnly&&$('ssid').readOnly,'demo locks');$('toggle').click();await delay(830);$('nearby').firstElementChild.click();expect($('ssid').value==='书房 Wi-Fi','demo select');$('connect').click();expect(synthetic.ssid==='书房 Wi-Fi','demo join');$('demoMode').click();expect($('join').hidden&&device.lan,'demo LAN');$('demoMode').click();$('swatches').children[2].click();await delay(350);expect(synthetic.hue===100,'demo color')})().then(()=>document.documentElement.dataset.test='pass').catch(e=>document.documentElement.dataset.test=e.message)"""
        check('standalone demo',demo().replace('</body>','<script>'+TEST+demo_test+'</script></body>'),1024)
        if args.shots:
            wifi="$('toggle').click();await delay(850);"
            for name,op,h in [
                ('手机换色.png','',750),
                ('搜索WiFi.png',wifi,1350),
                ('选择WiFi.png',wifi+"$('nearby').firstElementChild.click();$('password').blur();",1350),
                ('连接失败.png',"Object.assign(synthetic,{ssid:'书房 Wi-Fi',wifi:'failed',reason:'请检查家庭 Wi-Fi 密码。'});render({...synthetic});"+wifi,1350),
                ('家庭网络.png',"$('swatches').children[2].click();await delay(350);homeSample();render({...synthetic});"+wifi,1510),
                ('同网控制.png',"synthetic.lan=true;homeSample();render({...synthetic});$('toggle').click()",990)]:
                check(name,render(TEST+"""(async()=>{await ready();"""+op+""";await delay(110);expect(document.documentElement.scrollWidth<=innerWidth,'overflow');document.documentElement.dataset.test='pass'})().catch(e=>document.documentElement.dataset.test=e.message)"""),390,h,True)
            check('配对.png',render("setTimeout(()=>document.documentElement.dataset.test='pass',260)",PAIR_MOCK,True),390,740,True)
if __name__=='__main__':run()
