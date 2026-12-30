using System;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Threading;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.ServiceProcess;
using Microsoft.Win32.SafeHandles;

// Only forwards a fresh, signed phone result to the existing provider.
// Windows passwords and PINs are never loaded by the service.
partial class Link : ServiceBase {
 const string NameTag="FaceLinkBoot";
 const string Sid="S-1-5-80-3106703864-149116988-1241717647-1242358896-2085679359";
 const string Pipe="FaceLink.Unlock";
 const int Window=90000;
 static readonly string Root=AppDomain.CurrentDomain.BaseDirectory;
 readonly Stopwatch clock=Stopwatch.StartNew();

 readonly ManualResetEvent end=new ManualResetEvent(false);
 int round;
 uint target;
 readonly object gate=new object();
 readonly AutoResetEvent wake=new AutoResetEvent(false);
 bool shutdown,pending,afterLogout;
 uint console;
 const int Cooldown=5000, RecentWindow=1000;
 static bool LocalLogout(uint id,uint active,uint previous){
  return id!=0&&id!=uint.MaxValue&&(id==active||id==previous);
 }
 static bool CanTrigger(long age,string reply,int delay=Cooldown){
  return age>=delay+RecentWindow&&reply=="ACTIVE";
 }
 const int MaxRounds=3, RetryDelay=3000;
 enum Decision { Stop, Retry, Match, Exhausted }
 static readonly System.Text.RegularExpressions.Regex Miss=new System.Text.RegularExpressions.Regex(
  @"\ASCREEN_(?:ON|OFF) (?:LOCKED )?(?:NO_FACE|TOO_FAR|BAD_FRAME|MULTIPLE|REJECT (?:-?0\.[0-9]{3}|-1\.000)) [0-9]{1,5}ms\z");
 [DllImport("kernel32.dll")]static extern ulong GetTickCount64();
 [DllImport("kernel32.dll")]static extern uint WTSGetActiveConsoleSessionId();
 [DllImport("kernel32.dll",SetLastError=true)]static extern bool GetNamedPipeServerProcessId(SafePipeHandle h,out uint pid);
 [DllImport("wtsapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)]static extern bool WTSQuerySessionInformation(IntPtr server,uint session,int kind,out IntPtr ptr,out uint len);
 [DllImport("wtsapi32.dll")]static extern void WTSFreeMemory(IntPtr p);
   [DllImport("ws2_32.dll")] static extern IntPtr socket(int af,int type,int protocol);
 [DllImport("ws2_32.dll")] static extern int connect(IntPtr s,byte[] address,int len);
 [DllImport("ws2_32.dll")] static extern int closesocket(IntPtr s);
 [DllImport("ws2_32.dll")] static extern int WSAGetLastError();
 [DllImport("ws2_32.dll")] static extern int setsockopt(IntPtr s,int level,int opt,ref int val,int len);
 [DllImport("ws2_32.dll")] static extern int send(IntPtr s,byte[] b,int len,int flags);
 [DllImport("ws2_32.dll")] static extern int recv(IntPtr s,byte[] b,int len,int flags);


 static void Check(int n){if(n<0)throw new IOException("WinSock "+WSAGetLastError());}
 static void Log(string s){
  try{if(!File.Exists(Path.Combine(Root,"events.log")))return;File.AppendAllText(Path.Combine(Root,"events.log"),DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff")+" "+s+Environment.NewLine);}catch(IOException){}catch(UnauthorizedAccessException){}
 }
 static bool Empty(uint id){
  if(id==0||id==uint.MaxValue||id!=WTSGetActiveConsoleSessionId())return false;
  IntPtr p;uint len;
  if(!WTSQuerySessionInformation(IntPtr.Zero,id,5,out p,out len))return false;
  try{return len>=2&&p!=IntPtr.Zero&&Marshal.ReadInt16(p)==0;}
  finally{WTSFreeMemory(p);}
 }
 static bool LogonScreen(uint session,uint pid){
  foreach(var proc in Process.GetProcessesByName("LogonUI"))using(proc){
   try{if((pid==0||proc.Id==pid)&&proc.SessionId==session)return true;}
   catch(InvalidOperationException){}
  }
  return false;
 }
 bool Eligible(uint sid){
  return !end.WaitOne(0)&&clock.ElapsedMilliseconds<Window&&(target==0||target==sid)&&Empty(sid);
 }
 // Request only FILE_READ_DATA, FILE_WRITE_DATA and SYNCHRONIZE. The default
 // .NET Framework duplex pipe open also requests FILE_CREATE_PIPE_INSTANCE.
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
 static extern SafePipeHandle CreateFileW(string name,uint access,uint share,IntPtr sa,uint create,uint flags,IntPtr template);
 static NamedPipeClientStream Client(string name){
  if(name.IndexOf((char)92)>=0)throw new InvalidDataException();
  const uint overlapped=0x40000000,sqosPresent=0x100000,identify=0x10000;
  var h=CreateFileW(@"\\.\pipe\"+name,0x00100003,0,IntPtr.Zero,3,overlapped|sqosPresent|identify,IntPtr.Zero);
  if(h.IsInvalid){
   int err=Marshal.GetLastWin32Error();h.Dispose();
   throw new System.ComponentModel.Win32Exception(err);
  }
  try{return new NamedPipeClientStream(PipeDirection.InOut,true,true,h);}
  catch{h.Dispose();throw;}
 }
 static bool IsConsoleServer(NamedPipeClientStream pipe,uint id){
  uint pid;
  return ConsolePeer(pipe,id,out pid);
 }
 static bool ConsolePeer(NamedPipeClientStream pipe,uint id,out uint pid){
  uint session;pid=0;
  return Bridge.GetNamedPipeServerSessionId(pipe.SafePipeHandle,out session)&&session==id&&
   GetNamedPipeServerProcessId(pipe.SafePipeHandle,out pid)&&pid!=0&&LogonScreen(id,pid);
 }
 static Decision EvaluateRound(byte[] cert,byte[] nonce,string packet,long elapsed,int number){
  if(number<1||number>MaxRounds||nonce==null||nonce.Length!=32||elapsed<0||elapsed>10000)return Decision.Stop;
  string result=Bridge.Verify(cert,nonce,packet);
  if(LoginProbe.Evaluate(result)=="FACE_ONLY_SIMULATION")return Decision.Match;
  if(!Miss.IsMatch(result))return Decision.Stop;
  return number<MaxRounds?Decision.Retry:Decision.Exhausted;
 }
 Decision Attempt(IntPtr socket,uint id,byte[] cert){
  using(var pipe=Client(Pipe)){

   if(!Eligible(id)||!IsConsoleServer(pipe,id)){Log("NO_CONSOLE_PROVIDER");return Decision.Stop;}
   Bridge.Send(pipe,"CHALLENGE");
   string reply=Bridge.Read(pipe,1500);
   if(reply=="DENIED"){Log("USER_NOT_READY");return Decision.Stop;}
   byte[] nonce=Convert.FromBase64String(reply);
   if(nonce.Length!=32||!Eligible(id)||round>=MaxRounds)return Decision.Stop;
   round++;
   var elapsed=Stopwatch.StartNew();
   Log("PHONE_REQUEST "+round+"/"+MaxRounds);
   byte[] b=new byte[33];b[0]=(byte)'S';Buffer.BlockCopy(nonce,0,b,1,32);
   if(send(socket,b,b.Length,0)!=b.Length)throw new IOException("send failed");
   string packet=ReadLine(socket);
   Decision decision=EvaluateRound(cert,nonce,packet,elapsed.ElapsedMilliseconds,round);
   if(!Eligible(id)||!IsConsoleServer(pipe,id)||elapsed.ElapsedMilliseconds>10000){Log("STALE");return Decision.Stop;}
   if(decision==Decision.Retry||decision==Decision.Exhausted)return decision;
   if(decision==Decision.Stop){Log("NO_MATCH_OR_TIMEOUT PIN_AVAILABLE");return Decision.Stop;}
   Bridge.Send(pipe,packet);
   Log(Bridge.Read(pipe,2500)=="OK"?"PROVIDER_ACCEPTED":"PROVIDER_DENIED");
   return Decision.Stop;
  }
 }
 uint RunBoot(){
  try{
   using(var init=new TcpClient()){}
   byte[] cert=File.ReadAllBytes(Path.Combine(Root,"LoginLab","device.cer"));
   int tries=0;
   uint firstSession=0;
   while(!end.WaitOne(0)&&clock.ElapsedMilliseconds<Window-12000&&tries<12&&round<MaxRounds){
    uint id=WTSGetActiveConsoleSessionId();
    if(round>0&&(id!=firstSession||!Eligible(id)||!LogonScreen(id,0)))break;
    if(!Eligible(id)||!LogonScreen(id,0)){end.WaitOne(500);continue;}
    IntPtr s=IntPtr.Zero;
    bool retry=false;
    try{
     Log("CONNECT "+(++tries)+" session="+id);
     s=OpenLink();
     if(!Eligible(id))break;
     if(Exchange(s,'K')!="FACELINK-LAB-2"){Log("INCOMPATIBLE");break;}
     if(round==0)firstSession=id;
     Decision result=Attempt(s,id,cert);
     if(result==Decision.Exhausted){Log("ROUNDS_EXHAUSTED PIN_AVAILABLE");return id;}
     retry=result==Decision.Retry;
     if(round>0&&!retry)break;
    }catch(Exception e){
     Log("FAIL "+e.GetType().Name+" "+(e is System.ComponentModel.Win32Exception?((System.ComponentModel.Win32Exception)e).NativeErrorCode:e.HResult));
     if(round!=0||tries>=12||e is UnauthorizedAccessException)break;
    }finally{if(s!=IntPtr.Zero)closesocket(s);}
    if(tries>=12||clock.ElapsedMilliseconds>=Window-12000-RetryDelay)break;
    if(retry)Log("RETRY_IN_3S");
    if(end.WaitOne(retry?RetryDelay:2000))break;
   }
  }catch(Exception e){Log("ERROR "+e.GetType().Name);}
  return 0;

 }
 // GetLastInputInfo is session-local. Wait an extra second so that the
 // provider's one-second activity window cannot include the logout click.
 static bool OfferInputRetry(uint missed,bool cancelled){
  return !cancelled&&missed!=0&&missed!=uint.MaxValue;
 }
 bool AwaitInput(uint expected=0){
  int delay=expected==0?Cooldown:RetryDelay;
  string prefix=expected==0?"LOGOFF":"BOOT_RETRY";
  clock.Restart();
  Log(prefix+"_COOLDOWN");
  if(end.WaitOne(delay+RecentWindow))return false;
  Log(prefix+"_WAIT_INPUT");
  string last="";
  while(!end.WaitOne(0)){
   uint id=WTSGetActiveConsoleSessionId();
   if(expected!=0&&id!=expected){Log("BOOT_RETRY_SESSION_CHANGED");return false;}
   if(Empty(id)&&LogonScreen(id,0)){
    try{
     using(var pipe=Client(Pipe)){
      uint pid;
      if(!ConsolePeer(pipe,id,out pid))throw new InvalidDataException();
      Bridge.Send(pipe,"RECENT_INPUT");
      string answer=Bridge.Read(pipe,1200);
      // ServeClient disconnects immediately after the final byte is read.
      // Revalidate the previously checked peer against the live console.
      if(CanTrigger(clock.ElapsedMilliseconds,answer,delay)&&!end.WaitOne(0)){
       if(Empty(id)&&LogonScreen(id,pid)){
        target=id;
        Log(prefix+"_INPUT session="+id);
        return true;
       }
       if(last!="stale")Log("INPUT_STALE");
       last="stale";
      }else{
       string state=answer=="IDLE"?"READY":"DENIED";
       if(last!=state)Log("INPUT_CHANNEL "+state);
       last=state;
      }
     }
    }catch(Exception e){
     string error=e.GetType().Name;
     if(last!=error)Log("INPUT_WAIT "+error);
     last=error;
    }
   }
   if(end.WaitOne(400))break;
  }
  return false;
 }
 void Worker(){
  while(true){
   wake.WaitOne();
   bool logout;
   lock(gate){
    if(shutdown)return;
    if(!pending)continue;
    pending=false;logout=afterLogout;
    end.Reset();clock.Restart();round=0;target=0;
   }
   try{
    if(logout&&!AwaitInput())continue;
    if(end.WaitOne(0))continue;
    clock.Restart();
    uint missed=RunBoot();
    // Each exhausted batch waits for fresh input in the same signed-out console.
    while(OfferInputRetry(missed,end.WaitOne(0))&&AwaitInput(missed)&&!end.WaitOne(0)){
     round=0;
     clock.Restart();
     missed=RunBoot();
    }
   }catch(Exception e){Log("CYCLE_ERROR "+e.GetType().Name);}
   finally{Log("IDLE");}
  }
 }
 Link(){ServiceName=NameTag;AutoLog=false;CanHandleSessionChangeEvent=true;CanStop=true;CanShutdown=true;}
 protected override void OnStart(string[] args){
  using(var user=WindowsIdentity.GetCurrent()){
   if(!user.User.IsWellKnown(WellKnownSidType.LocalServiceSid)||!new WindowsPrincipal(user).IsInRole(new SecurityIdentifier(Sid)))throw new UnauthorizedAccessException();
  }
  Log("START 0.7.10");
  console=WTSGetActiveConsoleSessionId();
  pending=GetTickCount64()<=180000&&Process.GetProcessesByName("explorer").Length==0;
  new Thread(Worker){IsBackground=true}.Start();
  if(pending)wake.Set();else Log("IDLE");
 }
 protected override void OnSessionChange(SessionChangeDescription d){
  HandleChange(d.Reason,(uint)d.SessionId,WTSGetActiveConsoleSessionId());
 }
 void HandleChange(SessionChangeReason reason,uint id,uint active){
  lock(gate){
   if(shutdown)return;
   if(reason==SessionChangeReason.ConsoleConnect&&id==active){console=id;return;}
   if(!LocalLogout(id,active,console))return;
   if(reason==SessionChangeReason.SessionLogoff){
    end.Set();afterLogout=true;pending=true;
    Log("CONSOLE_LOGOFF");wake.Set();
   }else if(reason==SessionChangeReason.SessionLogon||reason==SessionChangeReason.SessionUnlock){
    console=id;pending=false;end.Set();Log("CONSOLE_SIGNED_IN");
   }
  }
 }
 protected override void OnShutdown(){OnStop();}
 protected override void OnStop(){
  lock(gate){shutdown=true;pending=false;end.Set();wake.Set();}
  Log("STOP");
 }
 static void Main(){ServiceBase.Run(new Link());}
}
