using System;
using System.Diagnostics;
using System.Text;
using System.IO;
partial class Link {
 static IntPtr OpenLink(){
  byte[] a=new byte[30]; a[0]=32;
  string config=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"LoginLab\phone.mac");
  if(!File.Exists(config))config=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"phone.mac");
  string mac=(File.Exists(config)?File.ReadAllText(config):Environment.GetEnvironmentVariable("FACELINK_BT_ADDRESS")??"").Replace(":","").Replace("-","").Trim();
  ulong address;
  if(mac.Length!=12||!ulong.TryParse(mac,System.Globalization.NumberStyles.AllowHexSpecifier,System.Globalization.CultureInfo.InvariantCulture,out address)||address==0)
   throw new IOException("请先在配对窗口填写手机蓝牙地址。");
  BitConverter.GetBytes(address).CopyTo(a,2);
  new Guid("a65932ce-9b31-49ae-b02a-7930833b3d49").ToByteArray().CopyTo(a,10);
  IntPtr s=socket(32,1,3);
  try{
   Stopwatch t=Stopwatch.StartNew();
   Check(connect(s,a,a.Length));
   
   int timeout=12000;
   Check(setsockopt(s,65535,0x1006,ref timeout,4));
   return s;
  }catch{closesocket(s);throw;}
 }
 static string Exchange(IntPtr s,char c){
    Check(send(s,new byte[]{(byte)c},1,0));
    return ReadLine(s);
 }
 static string ReadLine(IntPtr s){
    byte[] buf=new byte[1024];int count=0;
    while(count<buf.Length){
     byte[] part=new byte[buf.Length-count];int n=recv(s,part,part.Length,0);Check(n);
     if(n==0)throw new IOException("Disconnected");
     Array.Copy(part,0,buf,count,n);count+=n;if(buf[count-1]==10)break;
    }
    string r=Encoding.UTF8.GetString(buf,0,count).Trim();
   if(count==buf.Length)throw new IOException("Response too long");
   return r;
 }
}
