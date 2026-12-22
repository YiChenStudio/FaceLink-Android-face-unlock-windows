using System;
using System.Diagnostics;
using System.Threading;
using System.IO;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Drawing;

partial class Link : Form {
 [DllImport("wtsapi32.dll",SetLastError=true)] static extern bool WTSRegisterSessionNotification(IntPtr hwnd,int flags);
 [DllImport("wtsapi32.dll")] static extern bool WTSUnRegisterSessionNotification(IntPtr hwnd);
 [DllImport("user32.dll")] static extern IntPtr RegisterPowerSettingNotification(IntPtr hwnd,ref Guid id,int flags);
 [DllImport("user32.dll")] static extern bool UnregisterPowerSettingNotification(IntPtr h);
 [StructLayout(LayoutKind.Sequential)] struct Input { public uint size,time; }
 [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref Input input);
 readonly Guid displayId=new Guid("6FE69556-704A-47A0-8F24-C28D936FDA47");
 readonly NotifyIcon tray=new NotifyIcon();
 readonly AutoResetEvent wake=new AutoResetEvent(false);
 readonly Stopwatch clock=Stopwatch.StartNew();
 readonly System.Windows.Forms.Timer poll=new System.Windows.Forms.Timer();
 readonly object sync=new object();
 volatile bool stopping;
 bool locked,used,off;
 int epoch,pending=-1;
 LoginProbe attempt;
 readonly WatchRetry retry=new WatchRetry();
 static string ProcessUserSid(){
  using(var who=System.Security.Principal.WindowsIdentity.GetCurrent())return who.User.Value;
 }
 static int SessionNumber(){using(var proc=Process.GetCurrentProcess())return proc.SessionId;}
 long armed,expiry;
 uint last;
 IntPtr power;
 static readonly string file=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"FaceLink07-watch.log");
 static void Record(string message){
  lock(typeof(Link)){
   try{File.AppendAllText(file,DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff")+"  "+message+Environment.NewLine);}catch(IOException){}
  }
 }
 void Status(string s){
  Record(s);
  if(!stopping&&IsHandleCreated)BeginInvoke((Action)(()=>tray.Text="FaceLink · "+s.Substring(0,Math.Min(48,s.Length))));
 }
 uint Activity(){
  Input i=new Input{size=8};
  return GetLastInputInfo(ref i)?i.time:last;
 }
 void Session(bool state){
  lock(sync){
   epoch++;pending=-1;locked=state;used=false;retry.Reset();last=Activity();armed=clock.ElapsedMilliseconds+5000;
   if(state)summary="未触发。请锁屏 5 秒后再移动鼠标。";
   else if(summary!=null){Notice(summary);summary=null;}
   Record(state?"LOCK 5s":"UNLOCK");
  }
 }
 void Request(string reason){
  lock(sync){
   long now=clock.ElapsedMilliseconds;
   if(!locked||used||now<armed||!retry.Allow(reason,last))return;
   used=true;pending=epoch;expiry=now+10000;attempt=new LoginProbe(SessionNumber(),ProcessUserSid(),epoch,expiry);
   summary="已触发，登录前未收到有效结果"; Beep(520);Record("TRIGGER "+reason);wake.Set();
  }
 }
 protected override void WndProc(ref Message m){
  if(m.Msg==0x2b1){
   int code=m.WParam.ToInt32();
   if(code==7||code==8)Session(code==7);
  }
  if(m.Msg==0x218&&m.WParam.ToInt32()==0x8013&&m.LParam!=IntPtr.Zero){
   Guid id=(Guid)Marshal.PtrToStructure(m.LParam,typeof(Guid));
   if(id==displayId&&Marshal.ReadInt32(m.LParam,16)==4){
    int state=Marshal.ReadInt32(m.LParam,20);
    if(state==0)off=true;
    if(state==1&&off){off=false;Request("DISPLAY_ON");}
   }
  }
  base.WndProc(ref m);
 }
 readonly EventWaitHandle labRequest=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\FaceLinkYield");
 bool LabActive(){
  Mutex lab;
  if(!Mutex.TryOpenExisting(@"Local\FaceLinkLabActive",out lab))return false;
  lab.Dispose();return true;
 }
 void Worker(){
  int pause=1;
  while(!stopping){
   if(LabActive()){Thread.Sleep(300);continue;}
   IntPtr s=IntPtr.Zero;
   try{
    long t=clock.ElapsedMilliseconds;
    s=OpenLink();
    if(!Exchange(s,'P').EndsWith(" PONG"))throw new IOException("PONG missing");
    Status("蓝牙已连接 "+(clock.ElapsedMilliseconds-t)+"ms");pause=1;
    while(!stopping){
     int job;
     lock(sync){
      job=pending;pending=-1;
      if(job>=0&&(job!=epoch||!locked||clock.ElapsedMilliseconds>expiry)){
       Record("EXPIRED");job=-1;
      }
     }
     if(job>=0){
      t=clock.ElapsedMilliseconds;
      string service;string r=CrossVerify(s,out service);
      lock(sync){
       if(epoch!=job||!locked||clock.ElapsedMilliseconds>expiry)Record("STALE result ignored");
       else {
        long ms=clock.ElapsedMilliseconds-t;Status("RESULT "+r+" RTT "+ms+"ms");
        string decision=attempt.Finish(SessionNumber(),ProcessUserSid(),epoch,locked,clock.ElapsedMilliseconds,r);
        if(service=="PROVIDER_ACCEPTED"&&decision=="FACE_ONLY_SIMULATION"){
         Record("WINDOWS_UNLOCK_REQUESTED");Feedback(r,ms,true,true);
        }else{
         if(service=="PROVIDER_DENIED")decision="PROVIDER_DENIED";
         else if(service!="LOCAL_ONLY"&&service!="PROVIDER_ACCEPTED"&&service!=decision)decision="SERVICE_DISAGREES";
         Record("LOGIN_TEST "+decision);Feedback(r,ms,decision=="FACE_ONLY_SIMULATION");
         if(service!="PROVIDER_ACCEPTED" && retry.Schedule(r,unchecked((uint)Environment.TickCount))){
          last=Activity();armed=clock.ElapsedMilliseconds+3000;used=false;
          Record("RETRY waiting for new input after 3s");
         }
        }
       }
      }
     }else {
      int signal=WaitHandle.WaitAny(new WaitHandle[]{wake,labRequest},20000);
      if(signal==1&&LabActive()){Record("PAUSE FOR LOGIN LAB");break;}
      if(signal!=WaitHandle.WaitTimeout)continue;
      if(!Exchange(s,'P').EndsWith(" PONG"))throw new IOException("PONG missing");
      Record("HEARTBEAT OK");
     }
    }
   }catch(Exception e){Status("连接异常 "+e.Message);}
   finally{if(s!=IntPtr.Zero)closesocket(s);}
   if(!stopping){wake.WaitOne(pause*1000);pause=Math.Min(20,pause*2);}
  }
 }
 void StartMonitor(){
  if(!WTSRegisterSessionNotification(Handle,0))throw new System.ComponentModel.Win32Exception();
  Guid id=displayId;
  power=RegisterPowerSettingNotification(Handle,ref id,0);
  Record("START display="+(power!=IntPtr.Zero));
  tray.Icon=SystemIcons.Information;
  tray.Text="FaceLink · 正在连接";
  var menu=new ContextMenuStrip();
  var chimes=new ToolStripMenuItem("识别提示音"){Checked=true,CheckOnClick=true};
  chimes.CheckedChanged+=(a,b)=>sound=chimes.Checked;
  menu.Items.Add("重新绑定手机",null,(a,b)=>Process.Start(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"FaceLinkPair.exe")));
  menu.Items.Add(chimes);
  menu.Items.Add("试听匹配成功提示音",null,(a,b)=>Beep(660,990));
  menu.Items.Add("查看测试记录",null,(a,b)=>Process.Start("notepad.exe",Path.GetFullPath(file)));
  menu.Items.Add("退出 FaceLink",null,(a,b)=>Application.ExitThread());
  tray.ContextMenuStrip=menu;tray.Visible=true;
  poll.Interval=250;poll.Tick+=(a,b)=>{
   lock(sync){
    if(!locked||used)return;
    uint cur=Activity();if(cur!=last){last=cur;Request("INPUT");}
   }
  };poll.Start();
  new Thread(Worker){IsBackground=true}.Start();
 }
 [STAThread] static void Main(string[] args){
  Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
  bool fresh;
  using(var mutex=new Mutex(true,"Local\\FaceLinkWatcher",out fresh)){
   if(!fresh)return;
   using(var init=new TcpClient()){}
   using(var f=new Link()){
    try{f.StartMonitor();Application.Run();}
    catch(Exception e){Record(e.ToString());}
    finally{
     f.stopping=true;f.wake.Set();f.poll.Stop();
     f.tray.Visible=false;f.tray.Dispose();
     if(f.power!=IntPtr.Zero)UnregisterPowerSettingNotification(f.power);
     WTSUnRegisterSessionNotification(f.Handle);Record("STOP");
    }
   }
  }
 }
}
