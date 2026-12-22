using System;
using System.IO;
using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Text;

sealed class PairPhone : Form {
 static bool setup,confirmed;
 TextBox address;
 static bool Elevated(){
  using(var id=System.Security.Principal.WindowsIdentity.GetCurrent())
   return new System.Security.Principal.WindowsPrincipal(id).IsInRole(System.Security.Principal.WindowsBuiltInRole.Administrator);
 }
 const string Target="LoginLab\\device.cer";
 const string Pin="LoginLab\\device.sha256";
 static string Hash(byte[] bytes){
  using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(bytes)).Replace("-","");
 }
 static string Normalize(string input){return Regex.Replace(input,@"[\s:-]","").ToUpperInvariant();}
 static void Validate(byte[] raw){
  if(raw.Length<100||raw.Length>16384||X509Certificate2.GetCertContentType(raw)!=X509ContentType.Cert)
   throw new InvalidDataException("请选择手机导出的 DER 格式公开证书。");
  using(var cert=new X509Certificate2(raw))
  using(var rsa=cert.GetRSAPublicKey()){
   if(cert.HasPrivateKey||rsa==null||rsa.KeySize!=2048||Hash(cert.RawData)!=Hash(raw))
    throw new InvalidDataException("证书格式不符合 FaceLink 设备要求。");
  }
 }
 static byte[] ReadFile(string file){
  if(new FileInfo(file).Length>16384)throw new InvalidDataException("证书文件过大。");
  var raw=File.ReadAllBytes(file);Validate(raw);return raw;
 }
 static byte[] Usb(){
  string adb=null;
  foreach(var dir in (Environment.GetEnvironmentVariable("PATH")??"").Split(';')){
   var p=dir.Trim().Trim('"');
   if(p.Length<3||!Path.IsPathRooted(p))continue;
   var exe=Path.Combine(p,"adb.exe");
   if(File.Exists(exe)){adb=exe;break;}
  }
  if(adb==null)throw new IOException("找不到 adb，请选择证书文件或安装 Android 平台工具。");
  string tmp=Path.GetTempFileName();
  try{
   var info=new ProcessStartInfo(adb,"-d pull /sdcard/Android/data/local.facelink.public07/files/FaceLink-public.cer \""+tmp+"\""){
    UseShellExecute=false,CreateNoWindow=true,RedirectStandardError=true,RedirectStandardOutput=true
   };
   using(var proc=Process.Start(info)){
    var err=proc.StandardError.ReadToEndAsync();proc.BeginOutputReadLine();
    if(!proc.WaitForExit(15000)){proc.Kill();throw new IOException("读取超时，请确认手机上的 USB 调试授权。");}
    if(proc.ExitCode!=0){
     string msg=err.Result;
     if(msg.Contains("unauthorized"))throw new IOException("请解锁手机，在手机上允许此电脑进行 USB 调试。");
     if(msg.Contains("more than one"))throw new IOException("请只连接一台 USB 手机后重试。");
     if(msg.Contains("No such file"))throw new IOException("请先打开手机上的 FaceLink，等设备指纹出现再重试。");
     throw new IOException("未读取到证书。请检查 USB 数据线、调试授权，并打开手机上的 FaceLink。");
    }
   }
   return ReadFile(tmp);
  }finally{File.Delete(tmp);}
 }
 static void SaveFile(string path,byte[] value){
  string tmp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
  try{
   File.WriteAllBytes(tmp,value);
   if(File.Exists(path))File.Replace(tmp,path,null);
   else File.Move(tmp,path);
  }finally{if(File.Exists(tmp))File.Delete(tmp);}
 }
 static bool Bind(string dir,byte[] raw,string input,string initial){
  Validate(raw);string digest=Hash(raw);
  if(digest.Substring(0,16)!=Normalize(input))throw new InvalidDataException("指纹不一致，未更改绑定。请核对手机上的 16 位字符。");
  string dest=Path.Combine(dir,Target),pin=Path.Combine(dir,Pin);
  string old=File.Exists(dest)?Hash(File.ReadAllBytes(dest)):"";
  if(initial!=old)throw new IOException("绑定已被改动，请重新打开窗口。");
  if(old==digest&&File.Exists(pin)&&File.ReadAllText(pin).Trim()==digest)return false;
  if(old!=""&&old!=digest)SaveFile(dest+".previous",File.ReadAllBytes(dest));
  byte[] previous=File.Exists(pin)?File.ReadAllBytes(pin):null;
  SaveFile(pin,Encoding.ASCII.GetBytes(digest));
  try{if(old!=digest)SaveFile(dest,raw);}
  catch{if(previous!=null)SaveFile(pin,previous);else File.Delete(pin);throw;}
  return old!=digest;
 }
 readonly Color ink=Color.FromArgb(23,46,71),teal=Color.FromArgb(0,105,98);
 Label current,status;TextBox code;Button usb,file,apply;
 byte[] candidate;string initial;
 Label Row(string text,int top,int height,float size){
  var l=new Label{Left=26,Width=518,Top=top,Height=height,Text=text,Font=new Font("Microsoft YaHei UI",size),ForeColor=ink};
  Controls.Add(l);return l;
 }
 Button Btn(string text,int x,int y,int w){
  var b=new Button{Left=x,Top=y,Width=w,Height=43,Text=text,FlatStyle=FlatStyle.Flat,BackColor=Color.White,ForeColor=teal};
  Controls.Add(b);return b;
 }
 void UpdateCurrent(){
  initial=File.Exists(Target)?Hash(File.ReadAllBytes(Target)):"";
  current.Text=initial==""?"当前未绑定手机":"当前绑定    "+initial.Substring(0,16);
 }
 void Notify(string text,bool bad=false){status.Text=text;status.ForeColor=bad?Color.Firebrick:teal;}
 void SelectCertificate(byte[] bytes){
  candidate=bytes;code.Clear();
  if(!setup&&Hash(bytes)==initial&&File.Exists(Pin)&&File.ReadAllText(Pin).Trim()==initial){
   Notify("已绑定这台手机，公钥没有变化，无需重新绑定。");candidate=null;
  }else{Notify("证书已读取，请输入手机上显示的指纹。");code.Focus();}
  Changed();
 }
 void Changed(){apply.Enabled=candidate!=null&&Regex.IsMatch(Normalize(code.Text),"^[A-F0-9]{16}$");}
 async void ReadUsb(){
  if(!usb.Enabled)return;
  candidate=null;Changed();file.Enabled=usb.Enabled=false;Notify("正在读取手机公开证书…");
  try{var raw=await Task.Run(()=>Usb());if(!IsDisposed)SelectCertificate(raw);}
  catch(Exception ex){if(!IsDisposed)Notify(ex.Message,true);}
  finally{if(!IsDisposed)file.Enabled=usb.Enabled=true;}
 }
 PairPhone(){
  Text="FaceLink  /  重新绑定手机";Font=new Font("Microsoft YaHei UI",10);
  ClientSize=new Size(572,528);BackColor=Color.FromArgb(245,248,251);
  FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=false;StartPosition=FormStartPosition.CenterScreen;
  Row("绑定手机",20,43,18);
  current=Row("",68,30,10);UpdateCurrent();
  Row("1   从手机导出公开证书，复制到电脑并选择 .cer 文件。",110,30,10);
  usb=Btn("从 USB 读取",26,145,242);file=Btn("选择 .cer 文件",283,145,258);
  Row("2   输入手机显示的 16 位设备公钥指纹",207,30,10);
  code=new TextBox{Left=26,Top=243,Width=515,Font=new Font("Consolas",17),CharacterCasing=CharacterCasing.Upper,MaxLength=48};
  Controls.Add(code);code.TextChanged+=(s,e)=>Changed();
  Row("3   手机蓝牙地址（手机设置 → 关于手机 → 状态信息）",294,30,10);
  address=new TextBox{Left=26,Top=327,Width=515,CharacterCasing=CharacterCasing.Upper,MaxLength=20,Font=new Font("Consolas",15)};
  Controls.Add(address);
  if(File.Exists(@"LoginLab\phone.mac"))address.Text=File.ReadAllText(@"LoginLab\phone.mac").Trim();
  status=Row("",375,60,10);apply=Btn(setup?"确认绑定并继续":"确认绑定",26,453,515);apply.BackColor=teal;apply.ForeColor=Color.White;Changed();AcceptButton=apply;
  usb.Enabled=!Elevated();
  usb.Click+=(s,e)=>ReadUsb();
  if(usb.Enabled)Shown+=(s,e)=>ReadUsb();
  else Notify("管理员模式下请手动选择手机导出的公开证书。");
  file.Click+=(s,e)=>{
   using(var dialog=new OpenFileDialog{Filter="公开证书 (*.cer)|*.cer",RestoreDirectory=true}){
    if(dialog.ShowDialog(this)!=DialogResult.OK)return;
    candidate=null;Changed();
    try{SelectCertificate(ReadFile(dialog.FileName));}catch(Exception ex){Notify(ex.Message,true);}
   }
  };
  apply.Click+=(s,e)=>{
   try{
    string mac=Normalize(address.Text);
    if(!Regex.IsMatch(mac,"^[A-F0-9]{12}$")||mac=="000000000000"||mac=="FFFFFFFFFFFF")
     throw new InvalidDataException("请填写手机蓝牙地址，格式如 AA:BB:CC:DD:EE:FF。");
    bool changed=Bind(".",candidate,code.Text,initial);
    SaveFile(@"LoginLab\phone.mac",Encoding.ASCII.GetBytes(mac));
    confirmed=true;
    if(setup){Close();return;}
    UpdateCurrent();candidate=null;Changed();
    Notify(changed?"已保存。更换登录设备请重新运行安装器完成配置。":"已确认当前绑定。");
   }catch(Exception ex){Notify(ex.Message,true);}
  };
 }
 [STAThread]static int Main(string[] args){
  setup=Array.IndexOf(args,"--setup")>=0;
  Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
  if(!setup && File.Exists("uninstall.exe")){
   MessageBox.Show("如需重新绑定，请先退出托盘监听器，再重新运行公开版安装包并确认当前账户。","FaceLink");
   return 1;
  }
  Application.EnableVisualStyles();
  bool unique;
  using(var mutex=new System.Threading.Mutex(true,@"Local\FaceLinkPairPhone07",out unique)){
   if(!unique){MessageBox.Show("绑定窗口已打开。");return 1;}
   Directory.CreateDirectory("LoginLab");
   Application.Run(new PairPhone());
   return confirmed?0:1;
  }
 }
}
