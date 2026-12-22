using System;
using System.IO;
using System.Globalization;
using System.Net.Sockets;
using System.Diagnostics;
using System.Threading;
using System.Security.Principal;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Drawing;
using System.Windows.Forms;

partial class Link : Form {
 [DllImport("FaceLinkPreview.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
 static extern int RunPreview(string sid,int scenario,int matched);
 [DllImport("FaceLinkPreview.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
 static extern int TestUserArray(string sid);
 static string Sid(){using(var id=WindowsIdentity.GetCurrent())return id.User.Value;}
 static int Session(){using(var p=Process.GetCurrentProcess())return p.SessionId;}
 static readonly Regex Frame=LoginProbe.Frame;
 static readonly object logGuard=new object();
 static void TraceLine(string s){
  lock(logGuard) File.AppendAllText("lab.log",DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff")+" "+s+Environment.NewLine);
 }
 class Trial {
  readonly string user=Sid();readonly int session=Session();int used;
  public string Complete(string response,long ms,bool active){
   if(Interlocked.Exchange(ref used,1)!=0)return "DUPLICATE";
   if(!active||ms>10000||user!=Sid()||session!=Session())return "STALE";
   var m=Frame.Match(response);
   if(!m.Success)return "NO_MATCH";
   if(LoginProbe.Evaluate(response)!="FACE_ONLY_SIMULATION")return "INVALID";
   int result=RunPreview(user,2,1);
   return result==1?"PREVIEW_ONLY_NO_CREDENTIAL":"NATIVE_ERROR_"+result;
  }
 }
 static void Expect(bool ok){if(!ok)throw new Exception("self-test failed");}
 static void TestNative(){
  string id=Sid();
  int test=TestUserArray(id);
  if(test!=0)throw new Exception("V2 用户列表自检失败 "+test);
  TraceLine("V2 USER ARRAY PASS | simulated users | no default | no filter");
  int code=RunPreview(id,2,0);
  if(code!=0)throw new Exception("微软账户检查失败 "+code);
  Expect(RunPreview(id,1,1)==1);
  Expect(RunPreview("S-1-0-0",2,1)==13);
  Expect(RunPreview(id,3,1)==20);
  string good="SCREEN_OFF LOCKED MATCH 0.708 1531ms";
  var t=new Trial();
  Expect(t.Complete(good,1500,true)=="PREVIEW_ONLY_NO_CREDENTIAL");
  Expect(t.Complete(good,1500,true)=="DUPLICATE");
  Expect(new Trial().Complete(good,10001,true)=="STALE");
  Expect(new Trial().Complete(good,1,false)=="STALE");
  Expect(new Trial().Complete(good.Replace("0.708","0.120"),1,true)=="INVALID");
  Expect(new Trial().Complete("SCREEN_ON NO_FACE 1200ms",1,true)=="NO_MATCH");
  Expect(new Trial().Complete("SCREEN_ON MATCH 0.500 1243ms",1243,true)=="PREVIEW_ONLY_NO_CREDENTIAL");
  Expect(new Trial().Complete("SCREEN_ON MATCH 0.999",1,true)=="NO_MATCH");
  TraceLine("SELFTEST PASS 12 | MSA SID verified | LOGON + UNLOCK | credentials=0");
 }
 static readonly string mutexName=@"Local\FaceLinkLabActive";
 static string Live(Func<bool> active){
  bool unique;
  using(var guard=new Mutex(false,mutexName,out unique)){
   if(!unique)return "BUSY";
   using(var request=new EventWaitHandle(false,EventResetMode.AutoReset,@"Local\FaceLinkYield")){
    request.Set();
    Thread.Sleep(450);
    IntPtr s=IntPtr.Zero;
    try{
     var t=new Trial();
     s=OpenLink();
     if(!Exchange(s,'P').EndsWith(" PONG")||!active())return "CANCELLED";
     using(var broker=new BrokerClient()){
     TraceLine("BROKER START pid="+broker.Pid);
     var clock=Stopwatch.StartNew();
     string signedPacket;
     string response=SignedRequest(s,broker.Nonce,out signedPacket);
     long ms=clock.ElapsedMilliseconds;
     var result=t.Complete(response,ms,active());
     if(result=="PREVIEW_ONLY_NO_CREDENTIAL"){
      result=broker.Finish(signedPacket);
      if(result=="DEMO_READ_OK")result="BROKER_READ_OK";
      if(!active()||clock.ElapsedMilliseconds>10000)result="STALE";
      TraceLine(result+" | WINDOWS_CREDENTIALS=0");
     }
     string safe=Frame.IsMatch(response)?response:Regex.IsMatch(response,@"^SCREEN_(ON|OFF) (LOCKED )?(REJECT|NO_FACE|MULTIPLE|TOO_FAR|BUSY|BAD_FRAME|NO_TEMPLATE|ERROR)\b")?response.Substring(0,Math.Min(response.Length,90)):"INVALID";
     TraceLine("SIGNED07 "+safe+" RTT="+ms+"ms "+result);
     return result+"\n"+safe+"\n"+ms+" ms";
     }
    }finally{if(s!=IntPtr.Zero)closesocket(s);}
   }
  }
 }
 Label stage,detail;Button start;
 volatile bool running,closed;
 bool armed;
 Label TextRow(string s,int y,int h,float size,Color color){
  var l=new Label{Text=s,Left=32,Top=y,Width=586,Height=h,ForeColor=color,Font=new Font("Microsoft YaHei UI",size)};
  Controls.Add(l);return l;
 }
 Link(){
  Text="FaceLink  /  登录流程实验室";ClientSize=new Size(650,490);
  BackColor=Color.FromArgb(245,248,252);StartPosition=FormStartPosition.CenterScreen;
  FormBorderStyle=FormBorderStyle.FixedSingle;MaximizeBox=false;
  var dark=Color.FromArgb(25,46,74);var teal=Color.FromArgb(0,105,100);
  TextRow("FaceLink    /    本地模拟",24,36,13,teal);
  TextRow("微软账户 · 独立登录测试",63,51,21,dark);
  TextRow("当前账户已核对     /     独立后台进程     /     仅模拟",120,34,11,dark);
  stage=TextRow("等待测试",167,40,15,teal);
  detail=TextRow("点击下方按钮，等待 2 秒后在窗口内移动鼠标。\n手机将自动比对一次。此窗口不会锁定或解锁电脑。",211,87,10,dark);
  start=new Button{Left=32,Top=305,Width=235,Height=49,Text="模拟锁屏",BackColor=teal,ForeColor=Color.White,FlatStyle=FlatStyle.Flat,Font=new Font("Microsoft YaHei UI",12)};
  Controls.Add(start);
  var pair=new Button{Left=380,Top=305,Width=235,Height=49,Text="重新绑定手机",FlatStyle=FlatStyle.Flat,ForeColor=teal,Font=new Font("Microsoft YaHei UI",11)};
  pair.Click+=(sender,args)=>{if(!running&&!armed)Process.Start(Path.GetFullPath(@"..\FaceLinkPair.exe"));};
  Controls.Add(pair);
  AddVaultPanel();
  TextRow("人脸 ≥ 0.50    /    仅使用随机测试数据",430,40,10,dark);
  foreach(string line in ReverseLog()){
   var found=Regex.Match(line,@"^\S+ (\d\d:\d\d:\d\d)\.\d+ (SIGNED07) (.+) RTT=(\d+)ms (\S+)$");
   if(!found.Success||!line.Contains("SIGNED07 "))continue;
   ShowResult(found.Groups[5].Value+"\n"+found.Groups[3].Value+"\n"+found.Groups[4].Value+" ms",found.Groups[1].Value,found.Groups[2].Value=="SIGNED07");
   break;
  }
  start.Click+=async(a,b)=>{start.Enabled=false;vaultAction.Enabled=false;RefreshVault("等待本轮验证");stage.ForeColor=teal;stage.Text="模拟锁屏 · 请等 2 秒";detail.Text="请保持脸部正对手机前摄。";await Task.Delay(2000);if(!closed){stage.Text="移动鼠标触发比对";armed=true;}};
  MouseMove+=OnMove;foreach(Control c in Controls)c.MouseMove+=OnMove;
  FormClosing+=(a,b)=>{closed=true;armed=false;};
 }
 static string[] ReverseLog(){
  string[] lines=File.ReadAllLines("lab.log");Array.Reverse(lines);return lines;
 }
 void ShowResult(string r,string time,bool signed){
   bool pass=r.StartsWith("BROKER_READ_OK")||r.StartsWith("PREVIEW_ONLY_NO_CREDENTIAL")||r.StartsWith("DEMO_");
   if(r.StartsWith("BROKER_READ_OK"))RefreshVault(time+"  ·  独立进程已验签并解密样本");
   else if(r.StartsWith("DEMO_READ_OK"))RefreshVault(time+"  ·  测试数据解密成功");
   else if(r.StartsWith("DEMO_UNAVAILABLE"))RefreshVault("测试数据不可用，请检查设备绑定");
   else RefreshVault("本次未读取测试数据");
      stage.BackColor=Color.Transparent;
   stage.ForeColor=pass?Color.FromArgb(0,114,80):Color.FromArgb(179,57,34);
   if(r.StartsWith("STALE")||r.StartsWith("DENIED")||r.StartsWith("BUSY")||r.StartsWith("CANCELLED")){
    stage.Text="本次测试未完成    "+time;
    detail.Text=r.StartsWith("STALE")?"请求已过期，请重新模拟。":r.StartsWith("DENIED")?"后台未通过验证，未读取样本。":"设备忙或操作已取消，请重试。";
    return;
   }
   stage.Text=(pass?"人脸识别成功":"人脸未通过")+"    "+time;
      if(pass){
    var score=Frame.Match(r.Split('\n')[1]);
    detail.Text="人脸相似度 "+score.Groups[4].Value+"    /    "+r.Split('\n')[2]+"\n" + (signed?"设备签名已验证":"旧版记录，未验证设备签名") + " · 仅模拟，Windows 未解锁。";
   }else detail.Text=r.Contains("NO_FACE")?"未检测到人脸，请对准手机前摄后重试。":
      r.Contains("REJECT")?"人脸相似度未达标。":r.Contains("NO_TEMPLATE")?"请先在手机录入人脸。":r;

 }
 async void OnMove(object sender,MouseEventArgs e){
  if(!armed||running||!ContainsFocus)return;
  armed=false;running=true;stage.Text="正在通过蓝牙请求手机比对…";
  try{
   string r=await Task.Run(()=>Live(()=>!closed));
   if(closed)return;
   ShowResult(r,DateTime.Now.ToString("HH:mm:ss"),true);
  }catch(Exception ex){if(!closed){stage.ForeColor=Color.Firebrick;stage.Text="测试未完成";RefreshVault("本次未读取测试数据");detail.Text=ex.Message;}}
  finally{running=false;if(!closed){start.Enabled=true;vaultAction.Enabled=true;start.Text="再次模拟";}}
 }
 [STAThread]static int Main(string[] args){
  Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
  try{
   using(var init=new TcpClient()){}
   TestNative();ProofTests();VaultTests();
   if(args.Length>0){
    if(args[0]=="--selftest")BrokerTests();
    if(args[0]=="--idle-test")TestIdleWorker();
    if(args[0]=="--init-demo"){InitVault();return 0;}
    if(args[0]=="--probe")return Live(()=>true).StartsWith("BROKER_READ_OK")?0:2;
    return 0;
   }
   Application.EnableVisualStyles();Application.Run(new Link());return 0;
  }catch(Exception e){TraceLine("ERROR "+e.Message);if(args.Length==0)MessageBox.Show(e.Message);return 1;}
 }
}










