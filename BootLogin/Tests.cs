using System;
using System.IO;
using System.ServiceProcess;
using System.IO.Pipes;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
partial class Link{
 static int cases;
 static void CheckTest(bool b){if(!b)throw new Exception("Case "+cases);cases++;}
 static string Sign(RSA key,byte[] nonce,string result){
  var sig=key.SignData(PhoneProof.SignedData(nonce,result),HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1);
  return result+"|"+Convert.ToBase64String(sig);
 }
 static bool Pass(byte[] cert,byte[] nonce,string proof,long ms){
  try{return EvaluateRound(cert,nonce,proof,ms,1)==Decision.Match;}catch(InvalidDataException){return false;}catch(FormatException){return false;}
 }
 internal static void Tests(){
  Console.WriteLine("RSA");using(var key=new RSACng(2048))
  using(var other=new RSACng(2048)){
   var r=new CertificateRequest("CN=UnitTest",key,HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1);
   using(var tmp=r.CreateSelfSigned(DateTimeOffset.Now.AddMinutes(-5),DateTimeOffset.Now.AddMinutes(5))){
    byte[] cert=tmp.RawData,n=PhoneProof.Challenge();
    string text="SCREEN_OFF LOCKED MATCH 0.681 900ms";
    string valid=Sign(key,n,text);
    foreach(string miss in new[]{"NO_FACE","BAD_FRAME","TOO_FAR","MULTIPLE","REJECT 0.441","REJECT -0.102"}){
     string failed=Sign(key,n,text.Replace("MATCH 0.681",miss));
     CheckTest(EvaluateRound(cert,n,failed,900,1)==Decision.Retry);
     CheckTest(EvaluateRound(cert,n,failed,900,2)==Decision.Retry);
     CheckTest(EvaluateRound(cert,n,failed,900,3)==Decision.Exhausted);
     CheckTest(EvaluateRound(cert,n,failed,10001,1)==Decision.Stop);
     try{EvaluateRound(cert,PhoneProof.Challenge(),failed,900,2);CheckTest(false);}
     catch(InvalidDataException){CheckTest(true);}
    }
    foreach(string error in new[]{"TIMEOUT","ERROR","NO_TEMPLATE","MATCH 0.499","NO_FACE extra","BUSY"})
     CheckTest(EvaluateRound(cert,n,Sign(key,n,text.Replace("MATCH 0.681",error)),900,1)==Decision.Stop);
    CheckTest(EvaluateRound(cert,n,valid,500,2)==Decision.Match);
    CheckTest(EvaluateRound(cert,n,valid,500,3)==Decision.Match);
    CheckTest(EvaluateRound(cert,n,valid,500,4)==Decision.Stop);
    string noFace=Sign(key,n,text.Replace("MATCH 0.681","NO_FACE"));
    CheckTest(EvaluateRound(cert,n,noFace,10001,3)==Decision.Stop);
    CheckTest(EvaluateRound(cert,n,Sign(key,n,text.Replace("MATCH 0.681","TIMEOUT")),1000,3)==Decision.Stop);
    try{EvaluateRound(cert,n,Sign(other,n,text.Replace("MATCH 0.681","NO_FACE")),500,3);CheckTest(false);}
    catch(InvalidDataException){CheckTest(true);}
    CheckTest(Pass(cert,n,valid,500));
    CheckTest(!Pass(cert,n,valid,10001));
    CheckTest(!Pass(cert,n,valid,-1));
    CheckTest(!Pass(cert,PhoneProof.Challenge(),valid,100));
    CheckTest(!Pass(cert,n,valid.Replace("681","991"),100));
    CheckTest(!Pass(cert,n,Sign(other,n,text),100));
    CheckTest(!Pass(cert,n,text,100));
    CheckTest(!Pass(cert,n,text+"|!?",100));
    CheckTest(!Pass(cert,n,valid+"|",100));
    foreach(string s in new[]{"MATCH 0.499","MATCH 1.001","MATCH NaN","NO_FACE","MULTIPLE","REJECT 0.890","BAD_FRAME","TIMEOUT","NO_TEMPLATE","ERROR"}){
     CheckTest(!Pass(cert,n,Sign(key,n,text.Replace("MATCH 0.681",s)),100));
    }
   }
  }
  CheckTest(OfferInputRetry(1,false));
  CheckTest(!OfferInputRetry(0,false));
  CheckTest(!OfferInputRetry(uint.MaxValue,false));
  for(int cycle=0;cycle<100;cycle++)CheckTest(OfferInputRetry(2,false)&&!CanTrigger(2999,"ACTIVE",RetryDelay)&&CanTrigger(4500,"ACTIVE",RetryDelay));
  CheckTest(!OfferInputRetry(1,true));
  CheckTest(!CanTrigger(3999,"ACTIVE",RetryDelay));
  CheckTest(CanTrigger(4000,"ACTIVE",RetryDelay));
  CheckTest(CanTrigger(600000,"ACTIVE",RetryDelay));
  CheckTest(!CanTrigger(600000,"IDLE",RetryDelay));
  CheckTest(!CanTrigger(0,"ACTIVE"));
  CheckTest(!CanTrigger(5999,"ACTIVE"));
  CheckTest(CanTrigger(6000,"ACTIVE"));
  CheckTest(!CanTrigger(8000,"IDLE"));
  CheckTest(!CanTrigger(8000,"DENIED"));
  CheckTest(!CanTrigger(8000,null));
  CheckTest(LocalLogout(1,1,1));
  CheckTest(LocalLogout(1,uint.MaxValue,1));
  CheckTest(!LocalLogout(3,1,1));
  CheckTest(!LocalLogout(0,0,0));
  CheckTest(!LocalLogout(uint.MaxValue,uint.MaxValue,1));
  using(var service=new Link()){
   service.console=1;
   service.HandleChange(SessionChangeReason.SessionLogoff,3,1);
   CheckTest(!service.pending);
   service.HandleChange(SessionChangeReason.SessionLogoff,1,1);
   CheckTest(service.pending&&service.afterLogout&&service.end.WaitOne(0));
   service.HandleChange(SessionChangeReason.SessionLogon,1,1);
   CheckTest(!service.pending&&service.end.WaitOne(0));
   CheckTest(!OfferInputRetry(1,service.end.WaitOne(0)));
   service.HandleChange(SessionChangeReason.SessionLock,1,1);
   CheckTest(!service.pending);
   service.HandleChange(SessionChangeReason.SessionLogoff,1,1);
   CheckTest(service.pending&&service.afterLogout);
   service.HandleChange(SessionChangeReason.SessionUnlock,1,1);
   CheckTest(!service.pending&&service.end.WaitOne(0));
   service.OnStop();
   service.HandleChange(SessionChangeReason.SessionLogoff,1,1);
   CheckTest(!service.pending&&service.shutdown);
  }
  CheckTest(!Empty(0));CheckTest(!Empty(uint.MaxValue));
  string name="FaceLinkTests-"+Guid.NewGuid().ToString("N");
  using(var srv=new NamedPipeServerStream(name,PipeDirection.InOut,1,PipeTransmissionMode.Byte,PipeOptions.Asynchronous,4096,4096))
  {
   Console.WriteLine("Pipe");var wait=srv.BeginWaitForConnection(null,null);
   using(var cli=Client(name)){if(!wait.AsyncWaitHandle.WaitOne(3000))throw new Exception("no connection");srv.EndWaitForConnection(wait);Console.WriteLine("connected");
   Bridge.Send(cli,"PING");CheckTest(Bridge.Read(srv,1000)=="PING");
   Bridge.Send(srv,"PONG");CheckTest(Bridge.Read(cli,1000)=="PONG");
   CheckTest(!IsConsoleServer(cli,WTSGetActiveConsoleSessionId()));
   uint peer;
   CheckTest(GetNamedPipeServerProcessId(cli.SafePipeHandle,out peer)&&peer!=0);
   Bridge.Send(srv,"ACTIVE");
   string answer=Bridge.Read(cli,1200);
   srv.Disconnect();
   uint disconnected;
   CheckTest(!GetNamedPipeServerProcessId(cli.SafePipeHandle,out disconnected));
   CheckTest(CanTrigger(7000,answer)&&peer==(uint)System.Diagnostics.Process.GetCurrentProcess().Id);
   CheckTest(!LogonScreen(WTSGetActiveConsoleSessionId(),peer));}
  }
  Console.WriteLine("PASS "+cases);
 }
}
class BootTests{public static void Main(){try{Link.Tests();}catch(Exception e){Console.WriteLine(e);Environment.ExitCode=1;}}}
