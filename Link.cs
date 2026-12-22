using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Net.Sockets;
using System.Text;
using System.IO;
using System.Threading;
partial class Link {
 [DllImport("ws2_32.dll")] static extern IntPtr socket(int af,int type,int protocol);
 [DllImport("ws2_32.dll")] static extern int connect(IntPtr s,byte[] address,int len);
 [DllImport("ws2_32.dll")] static extern int closesocket(IntPtr s);
 [DllImport("ws2_32.dll")] static extern int WSAGetLastError();
 [DllImport("ws2_32.dll")] static extern int setsockopt(IntPtr s,int level,int opt,ref int val,int len);
 [DllImport("ws2_32.dll")] static extern int send(IntPtr s,byte[] b,int len,int flags);
 [DllImport("ws2_32.dll")] static extern int recv(IntPtr s,byte[] b,int len,int flags);
 static void Log(string s){
  string line=DateTime.Now.ToString("HH:mm:ss.fff")+"  "+s;
  Console.WriteLine(line);
  File.AppendAllText(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"FaceLink07-results.log"),line+Environment.NewLine);
 }
 static void Check(int n){if(n<0)throw new IOException("WinSock "+WSAGetLastError());}
 static void Test(string cmd){
  Stopwatch t=Stopwatch.StartNew();
  IntPtr s=OpenLink();
  try{
   Log("RFCOMM connected "+t.ElapsedMilliseconds+"ms");
      bool wait=cmd=="W";
   if(wait){cmd=new string('P',90)+"VVVVV";Log("请现在锁屏并看向前摄，等待 5 次结果");}
   foreach(char c in cmd){
        if(c=='P'&&!wait&&cmd.Length>90)continue;
    if(c=='V'&&wait)throw new IOException("等待锁屏超时");
    if(c=='-'){Thread.Sleep(3000);continue;}
    t.Restart();
    string r=Exchange(s,c);
        if(wait&&c=='P'){
     if(!r.Contains("SCREEN_OFF LOCKED PONG")){Thread.Sleep(1000);continue;}
     wait=false;Thread.Sleep(1200);
    }
    Log(r+" | RTT "+t.ElapsedMilliseconds+"ms");
    if(c=='V'){
     string outcome=r.Replace("SCREEN_ON ","").Replace("SCREEN_OFF ","").Replace("LOCKED ","").Split(' ')[0];
     switch(outcome){
      case "MATCH":Console.WriteLine("比对达标（仅测试）");break;
      case "REJECT":Console.WriteLine("相似度未达标");break;
      case "NO_FACE":Console.WriteLine("未检测到人脸");break;
      case "MULTIPLE":Console.WriteLine("多人入镜");break;
      case "TOO_FAR":Console.WriteLine("请靠近镜头");break;
      case "NO_TEMPLATE":throw new IOException("请先在手机端录入人脸");
      default:throw new IOException("比对未完成，请检查手机端状态");
     }
    }else if(!r.Contains(c=='P'?"PONG":"FRAME_OK"))throw new IOException("Unexpected response");
   }
  }finally{closesocket(s);}
 }
 #if !WATCH
 static int Main(string[] args){
  using(var init=new TcpClient()){}
  if(args.Length>0){try{Test(args[0]);return 0;}catch(Exception e){Log(e.Message);return 1;}}
  while(true){
   Console.WriteLine("\nFaceLink   MIX 2S   /   Bluetooth\n1  Ping\n2  Front camera\n3  Front camera x 5\n4  Camera after 15 seconds\n5  人脸比对一次\n6  连续比对五次\n7  15 秒后比对\n8  等待锁屏并连续比对\n9  重新绑定手机\n0  Exit");
   char key=Console.ReadKey(true).KeyChar;
   if(key=='9'){Process.Start(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"FaceLinkPair.exe"));continue;}
   if(key=='0')return 0;
   if(key<'1'||key>'8')continue;
   try{Test(key=='8'?"W":key=='5'?"V":key=='6'?"V-V-V-V-V":key=='7'?"P-----V":key=='1'?"P":key=='2'?"PC":key=='3'?"PC-C-C-C-C":"P-----C");}catch(Exception e){Log(e.Message);}
  }
 }
 
 #endif 
}
