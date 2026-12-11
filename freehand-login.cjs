const fs=require('node:fs');const path=require('node:path');const crypto=require('node:crypto');const http=require('node:http');
const BASE='https://auth.openai.com';const RESOURCE='https://api.openai.com/v1';const SCOPE='openid profile email offline_access resource.invoke chatgpt.tokens.use.direct';
function load(file){try{return JSON.parse(fs.readFileSync(file,'utf8'));}catch(e){if(e.code==='ENOENT')return {};throw Error('Не удалось прочитать аккаунты Freehand');}}
function save(file,data){fs.mkdirSync(path.dirname(file),{recursive:true});const tmp=file+'.scas-'+process.pid;fs.writeFileSync(tmp,typeof data==='string'?data:JSON.stringify(data,null,1)+'\n',{mode:0o600});fs.renameSync(tmp,file);}
function claims(token){try{return JSON.parse(Buffer.from(token.split('.')[1],'base64url').toString());}catch{throw Error('Некорректный ответ входа Freehand');}}
function validateToken(token,clientId,nonce,now=Date.now()){
 if(!token.access_token||!token.refresh_token||!Number.isFinite(Number(token.expires_in))||Number(token.expires_in)<=0||!token.id_token)throw Error('Неполный ответ входа Freehand');
 const value=claims(token.id_token);const audience=Array.isArray(value.aud)?value.aud:[value.aud];
 if(value.iss!==BASE||!audience.includes(clientId)||value.nonce!==nonce||!value.sub||!Number.isFinite(Number(value.exp))||Number(value.exp)*1000<now-60000)throw Error('Не удалось проверить вход Freehand');
 return value;
}
async function beginLogin(data,options={}){
 const home=data.home;const authFile=path.join(home,'auth.json');let hostId;
 try{hostId=fs.readFileSync(path.join(home,'host_id'),'utf8').trim();}catch(e){if(e.code!=='ENOENT')throw e;}
 if(!hostId?.startsWith('urn:uuid:')){hostId='urn:uuid:'+crypto.randomUUID();save(path.join(home,'host_id'),hostId+'\n');}
 const verifier=crypto.randomBytes(32).toString('base64url'),state=crypto.randomBytes(32).toString('base64url'),nonce=crypto.randomBytes(32).toString('base64url');
 let resolveCompletion,rejectCompletion,timer;const session={finished:false,error:null};
 session.completion=new Promise((resolve,reject)=>{resolveCompletion=resolve;rejectCompletion=reject;});session.completion.catch(()=>{});
 const server=http.createServer(async(req,res)=>{
  const url=new URL(req.url,'http://127.0.0.1');if(url.pathname!=='/auth/callback'){res.writeHead(404);res.end();return;}
  if(url.searchParams.get('state')!==state){res.writeHead(400);res.end('Login state mismatch');return;}
  if(session.processing||session.finished){res.writeHead(409);res.end();return;}session.processing=true;
  try{
   if(url.searchParams.get('error'))throw Error('Вход Freehand отменён');
   const clientId=url.searchParams.get('client_id'),code=url.searchParams.get('code');if(!code||!clientId||clientId==='dynamic_agent_client')throw Error('Неполный ответ входа Freehand');
   const body=new URLSearchParams({grant_type:'authorization_code',client_id:clientId,code,code_verifier:verifier,redirect_uri:redirectUri,resource:RESOURCE});
   const request=options.request||fetch;const response=await request(BASE+'/api/accounts/oauth/token',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded',Accept:'application/json','User-Agent':'freehand/scas'},body,signal:AbortSignal.timeout(60000)});
   if(!response.ok)throw Error('Сервис отклонил вход Freehand');const token=await response.json();const identity=validateToken(token,clientId,nonce);
   if(data.expectedSubject&&identity.sub!==data.expectedSubject)throw Error('Выполнен вход в другой аккаунт Freehand');
   const record=load(authFile);record.accounts||={};const scopes=String(token.scope||'').split(/\s+/).filter(Boolean);
   if(!scopes.includes('chatgpt.tokens.use.direct'))throw Error('Не предоставлен доступ к подписке ChatGPT для Freehand');
   record.accounts[identity.sub]={...(record.accounts[identity.sub]||{}),subject:identity.sub,email:identity.email||'',issuer:identity.iss,client_id:clientId,ext_agent_host_id:hostId,access_token:token.access_token,refresh_token:token.refresh_token,id_token:token.id_token,token_type:token.token_type||'Bearer',expires_at:Date.now()/1000+Number(token.expires_in),scopes,plan_usage:true,saved_at:new Date().toISOString()};record.active=identity.sub;save(authFile,record);
   if(data.resultPath)save(data.resultPath,{status:"complete",subject:identity.sub});
   res.writeHead(200,{'Content-Type':'text/html; charset=utf-8'});res.end('<meta charset="utf-8"><p>Вход выполнен. Можно вернуться в SCAS.</p>');session.finished=true;clearTimeout(timer);server.close();resolveCompletion();
  }catch(e){res.writeHead(400);res.end('Freehand login failed. Return to SCAS.');if(data.resultPath)try{save(data.resultPath,{status:"error",message:e.message});}catch{}session.error=e;session.finished=true;clearTimeout(timer);server.close();rejectCompletion(e);}
 });
 await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(options.port||0,'127.0.0.1',resolve);});
 const redirectUri='http://127.0.0.1:'+server.address().port+'/auth/callback';
 const params=new URLSearchParams({client_id:'dynamic_agent_client',response_type:'code',redirect_uri:redirectUri,scope:SCOPE,resource:RESOURCE,state,nonce,code_challenge:crypto.createHash('sha256').update(verifier).digest('base64url'),code_challenge_method:'S256',ext_agent_host_id:hostId,agent_name_hint:'Freehand'});
 session.url=BASE+'/api/accounts/authorize?'+params;session.close=()=>{clearTimeout(timer);server.close();};
 timer=setTimeout(()=>{session.error=Error('Время входа Freehand истекло');session.finished=true;server.close();rejectCompletion(session.error);},600000);return session;
}
module.exports={beginLogin,validateToken};
