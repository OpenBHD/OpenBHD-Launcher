'use strict'
const el=id=>document.getElementById(id)
const slots=[]
let local=null, current=null, down=false
function status(message){el('notice').textContent=message}
function available(s){
  return s.pc?.connectionState==='connected' && s.live && s.stream?.getVideoTracks()[0]?.readyState==='live'
}
function watch(step=0){
  const ready=slots.filter(available)
  const index=ready.indexOf(current)
  current=down && ready.length ? ready[index<0?0:(index+step+ready.length)%ready.length] : null
  const view=el('view'), stream=current?.stream||null
  if(view.srcObject!==stream){
    view.srcObject=stream
    if(stream)view.play().catch(()=>{
      if(view.srcObject===stream){
        view.controls=true
        status('Select Play on the video to start watching.')
      }
    })
  }
  el('empty').hidden=!!current
  el('empty').textContent=down?'Waiting for a live teammate':'Select “I’m down” to watch teammates'
  el('watch').textContent=current?'Watching '+current.name:ready.length+' live'
  el('pin').disabled=!current || !document.pictureInPictureEnabled
  el('previous').disabled=el('next').disabled=!down || ready.length<2
  for(const s of slots){
    s.label.textContent=s.name+' ('+(s.pc?.connectionState==='connected'?(s.live?'in play':'down'):s.pc?.connectionState||'unpaired')+')'
  }
}
function announce(s){
  if(s.dc?.readyState==='open')s.dc.send(JSON.stringify({name:el('name').value.trim()||'Teammate',live:!!local&&!down}))
}
function setDown(value){
  down=value
  el('down').setAttribute('aria-pressed',String(value))
  if(local)local.getVideoTracks()[0].enabled=!value
  slots.forEach(announce)
  watch()
}
function reset(s){
  const pc=s.pc
  s.pc=null
  s.live=false
  s.stream=null
  s.dc=null
  s.name='Slot '+s.number
  s.code.value=''
  pc?.close()
  watch()
}
function stop(){
  slots.forEach(reset)
  local?.getTracks().forEach(t=>t.stop())
  local=null
  el('preview').srcObject=null
  el('preview').style.display='none'
  status('Sharing stopped. All connections closed.')
}
async function share(){
  if(local)throw Error('Stop the current share first.')
  const stream=await navigator.mediaDevices.getDisplayMedia({
    video:{displaySurface:'window',frameRate:{ideal:15,max:20},width:{ideal:960}},
    monitorTypeSurfaces:'exclude',selfBrowserSurface:'exclude',audio:false
  })
  const track=stream.getVideoTracks()[0]
  if(track.getSettings().displaySurface!=='window'){
    stream.getTracks().forEach(t=>t.stop())
    throw Error('Select a game window. Desktop and tab capture are disabled.')
  }
  local=stream
  track.enabled=!down
  track.onended=stop
  el("preview").muted=true
  el('preview').srcObject=local
  el('preview').play().catch(()=>{el('preview').controls=true})
  el('preview').hidden=false
  el('preview').style.display='block'
  status('Check the game preview before pairing.')
}
function connect(s,initiator){
  if(!local)throw Error('Choose your game window before pairing.')
  if(s.pc)throw Error('Disconnect this slot before pairing again.')
  const pc=new RTCPeerConnection({iceServers:[]})
  s.pc=pc
  pc.addTrack(local.getVideoTracks()[0],local)
  function channel(dc){
    s.dc=dc
    dc.onopen=()=>announce(s)
    dc.onmessage=e=>{
      if(s.pc!==pc || typeof e.data!=='string'||e.data.length>512)return
      let msg
      try{msg=JSON.parse(e.data)}catch{return}
      if(typeof msg?.name!=='string'||typeof msg.live!=='boolean')return
      s.name=msg.name.slice(0,20)
      s.live=msg.live
      watch()
    }
    dc.onclose=()=>{if(s.pc===pc){s.live=false;watch()}}
  }
  if(initiator) channel(pc.createDataChannel('squad'))
  else pc.ondatachannel=e=>channel(e.channel)
  pc.ontrack=e=>{
    if(s.pc!==pc)return
    s.stream=new MediaStream([e.track])
    e.track.onended=()=>watch()
    watch()
  }
  pc.onconnectionstatechange=()=>{if(s.pc===pc)watch()}
  return pc
}
async function publish(s,pc,description){
  await pc.setLocalDescription(description)
  if(pc.iceGatheringState!=='complete'){
    await new Promise((resolve,reject)=>{
      const timer=setTimeout(()=>reject(Error('Pairing timed out. Reset this slot and retry.')),12000)
      pc.onicegatheringstatechange=()=>{
        if(pc.iceGatheringState==='complete'){clearTimeout(timer);resolve()}
      }
    })
  }
  if(s.pc!==pc)return
  s.code.value=btoa(JSON.stringify(pc.localDescription))
  status('Send the '+description.type+' in slot '+s.number+' privately to your teammate.')
}
async function offer(s){
  const pc=connect(s,true)
  await publish(s,pc,await pc.createOffer())
}
async function apply(s){
  let remote
  try{remote=JSON.parse(atob(s.code.value.trim()))}catch{throw Error('Paste a complete pairing code.')}
  if(typeof remote?.sdp!=='string'||remote.sdp.length>65536)throw Error('Invalid pairing data.')
  if(remote.type==='offer'){
    const pc=connect(s,false)
    await pc.setRemoteDescription(remote)
    await publish(s,pc,await pc.createAnswer())
  }else if(remote.type==='answer'&&s.pc?.signalingState==='have-local-offer'){
    await s.pc.setRemoteDescription(remote)
    s.code.value=''
    status('Pairing in progress.')
  }else throw Error('Use an empty slot for an offer or the original slot for its answer.')
}
function run(fn){return ()=>Promise.resolve().then(fn).catch(e=>status(e.message))}
for(let i=1;i<=3;i++){
  const card=document.createElement('section')
  card.innerHTML='<h2></h2><textarea placeholder="Pairing code" aria-label="Pairing code"></textarea><nav><button>Create offer</button><button>Copy</button><button>Apply code</button><button>Reset</button></nav>'
  el('cards').append(card)
  const s={number:i,code:card.querySelector('textarea'),label:card.querySelector('h2')}
  slots.push(s)
  reset(s)
  const actions=[()=>offer(s),()=>navigator.clipboard.writeText(s.code.value),()=>apply(s),()=>reset(s)]
  card.querySelectorAll('button').forEach((b,j)=>b.onclick=run(actions[j]))
}
el('name').onchange=()=>slots.forEach(announce)
el('share').onclick=run(share)
el('previous').onclick=()=>watch(-1)
el('next').onclick=()=>watch(1)
el('down').onclick=()=>setDown(true)
el('up').onclick=()=>setDown(false)
el('stop').onclick=el('leave').onclick=stop
el('pin').onclick=run(()=>el('view').requestPictureInPicture())
window.addEventListener('pagehide',stop)
window.addEventListener('keydown',e=>{
  if(e.target.matches('textarea,input'))return
  if(e.key==='ArrowLeft')watch(-1)
  if(e.key==='ArrowRight')watch(1)
})
watch()

// Detect the paired bright text regions on the English 4:3 respawn map.
// Read only the selected window's local preview. No frames are stored.
const sample=document.createElement('canvas')
sample.width=420
sample.height=315
const pixels=sample.getContext('2d',{willReadFrequently:true})
function medicScreen(source){
  const w=source.videoWidth||source.naturalWidth, h=source.videoHeight||source.naturalHeight
  if(!h||Math.abs(w/h-4/3)>.025)return false
  pixels.drawImage(source,0,0,420,315)
  function white(x,y,width,height){
    const data=pixels.getImageData(x,y,width,height).data
    let count=0
    for(let i=0;i<data.length;i+=4){
      if(Math.min(data[i],data[i+1],data[i+2])>164)count++
    }
    return count
  }
  const title=white(150,260,125,15), timer=white(366,157,28,15)
  return title>340&&title<920&&timer>12&&timer<195&&
    white(150,251,125,8)<22&&white(150,276,125,8)<22&&
    white(355,156,10,15)<10&&white(395,156,10,15)<10
}
let matches=0
function detectDown(){
  const v=el('preview')
  if(!local||down||!el('automatic').checked||v.readyState<2){
    matches=0
    return
  }
  matches=medicScreen(v)?matches+1:0
  if(matches>=3){
    matches=0
    setDown(true)
    status('Medic screen detected. Select Back in play after revival or respawn to resume sharing.')
  }
}
setInterval(detectDown,400)
