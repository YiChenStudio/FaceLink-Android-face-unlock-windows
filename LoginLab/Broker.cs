using System;
using System.IO;
using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Threading.Tasks;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

partial class Link {
 // Private, inherited stdin/stdout pipes. Single request per process, no listener.
 const string Protocol="FLB1";
 const int MaxLine=1536;
 static string ReadBounded(TextReader reader,int timeout){
  var read=Task.Run(delegate{
   var b=new StringBuilder();
   while(b.Length<=MaxLine){
    int ch=reader.Read();
    if(ch<0)throw new EndOfStreamException();
    if(ch==10)return b.ToString().TrimEnd('\r');
    if(ch<32&&ch!=13||ch>126)throw new InvalidDataException();
    b.Append((char)ch);
   }
   throw new InvalidDataException();
  });
  if(timeout<1||!read.Wait(timeout))throw new TimeoutException("后台进程超时");
  return read.Result;
 }
 static string ContextId(){
  using(var sha=SHA256.Create())
   return Convert.ToBase64String(sha.ComputeHash(Encoding.UTF8.GetBytes(Protocol+"|"+Sid()+"|"+Session().ToString(CultureInfo.InvariantCulture))));
 }
 static int BrokerMain(){
  try{
   if(!Console.IsInputRedirected||!Console.IsOutputRedirected)return 7;
   if(ReadBounded(Console.In,4000)!=Protocol+" "+ContextId()){Console.WriteLine("WRONG_CONTEXT");return 8;}
   byte[] certBytes=File.ReadAllBytes("device.cer");
   using(var cert=new X509Certificate2(certBytes))
   using(var rsa=cert.GetRSAPublicKey()){
    if(rsa==null||rsa.KeySize!=2048||RunPreview(Sid(),2,0)!=0)return 9;
    byte[] nonce=Challenge();
    var trial=new Trial();
    var clock=Stopwatch.StartNew();
    Console.WriteLine(Protocol+" "+Convert.ToBase64String(nonce));
    string packet=ReadBounded(Console.In,10000);
    string response=VerifyProof(rsa,nonce,packet);
    string decision=trial.Complete(response,clock.ElapsedMilliseconds,true);
    if(decision!="PREVIEW_ONLY_NO_CREDENTIAL"||clock.ElapsedMilliseconds>10000){
     Console.WriteLine("DENIED");return 0;
    }
    bool opened=new DemoVault(VaultFile,Sid(),certBytes).Check();
    Console.WriteLine(opened?"DEMO_READ_OK":"DEMO_UNAVAILABLE");
    return 0;
   }
  }catch(Exception){try{Console.WriteLine("DENIED");}catch(IOException){}return 10;}
 }
 sealed class BrokerClient:IDisposable {
  Process child;
  readonly Stopwatch elapsed=new Stopwatch();
  public readonly byte[] Nonce;
  bool consumed;
  public bool TimeoutExit(){return child.WaitForExit(13000)&&child.ExitCode==10;}
  public int Pid {get{return child.Id;}}
  public BrokerClient(bool wrong=false){
   try{
    var info=new ProcessStartInfo(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"FaceLinkBroker.exe")){
     UseShellExecute=false,RedirectStandardInput=true,RedirectStandardOutput=true,
     WorkingDirectory=AppDomain.CurrentDomain.BaseDirectory,CreateNoWindow=true
    };
    child=Process.Start(info);
    child.StandardInput.WriteLine(Protocol+" "+(wrong?"invalid":ContextId()));
    child.StandardInput.Flush();
    var greeting=ReadBounded(child.StandardOutput,5000);
    if(greeting=="WRONG_CONTEXT")throw new UnauthorizedAccessException("会话不一致");
    if(!greeting.StartsWith(Protocol+" ",StringComparison.Ordinal))throw new IOException("后台初始化失败，请检查设备证书");
    Nonce=Convert.FromBase64String(greeting.Substring(Protocol.Length+1));
    if(Nonce.Length!=32)throw new InvalidDataException();
    elapsed.Start();
   }catch{Dispose();throw;}
  }
  public string Finish(string packet){
   if(consumed||elapsed.ElapsedMilliseconds>10000)return "STALE";
   consumed=true;
   if(packet.Length>MaxLine||packet.IndexOfAny(new[]{'\r','\n'})>=0)return "DENIED";
   child.StandardInput.WriteLine(packet);
   child.StandardInput.Close();
   string verdict=ReadBounded(child.StandardOutput,11000);
   if(!child.WaitForExit(1500)||child.ExitCode!=0||elapsed.ElapsedMilliseconds>10000)return "DENIED";
   return verdict=="DEMO_READ_OK"||verdict=="DEMO_UNAVAILABLE"?verdict:"DENIED";
  }
  public void Dispose(){
   if(child==null)return;
   try{child.StandardInput.Close();}catch(IOException){}
   if(!child.WaitForExit(1000)){child.Kill();child.WaitForExit(1000);}
   child.Dispose();child=null;
  }
 }
 static void BrokerTests(){
  bool refused=false;
  try{using(var bad=new BrokerClient(true)){} }catch(UnauthorizedAccessException){refused=true;}
  Expect(refused);
  string first;
  using(var b=new BrokerClient()){
   first=Convert.ToBase64String(b.Nonce);
   using(var self=Process.GetCurrentProcess())Expect(b.Pid!=self.Id);
   Expect(b.Finish("MATCH")=="DENIED");
   Expect(b.Finish("MATCH")=="STALE");
  }
  using(var b=new BrokerClient()){
   Expect(first!=Convert.ToBase64String(b.Nonce));
   Expect(b.Finish("SCREEN_ON MATCH 0.800 1234ms|"+Convert.ToBase64String(new byte[256]))=="DENIED");
  }
  using(var b=new BrokerClient()){Expect(b.Finish(new string('x',MaxLine+1))=="DENIED");}
  TraceLine("BROKER SELFTEST PASS 7 | SAME_USER_ONLY");
 }
 static void TestIdleWorker(){
  using(var b=new BrokerClient())
  {
   Expect(b.TimeoutExit());
   TraceLine("BROKER TIMEOUT PASS | NO REQUEST");
  }
 }
}
internal static class BrokerEntry {
 [STAThread]public static int Main(){
  Directory.SetCurrentDirectory(AppDomain.CurrentDomain.BaseDirectory);
  return Link.StartWorker();
 }
}
partial class Link {internal static int StartWorker(){return BrokerMain();}}



