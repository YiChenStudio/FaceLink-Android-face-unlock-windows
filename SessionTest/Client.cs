using System;
using System.IO;
using System.IO.Pipes;
using System.Security.Principal;
partial class Link {
 // Performs the phone exchange for one attempt.
 // service: LOCAL_ONLY (no service, no provider), PROVIDER_ACCEPTED / PROVIDER_DENIED,
 // or the verdict of the old cross-session test service.
 static string CrossVerify(IntPtr s,out string service){
  service="LOCAL_ONLY";
  NamedPipeClientStream provider=null,svc=null;
  byte[] nonce=null;
  try{
   // 1) The unlock credential provider (LogonUI) issues the nonce when it is installed.
   provider=OpenProviderPipe();
   if(provider!=null){
    try{
     Bridge.Send(provider,"CHALLENGE");
     byte[] n=Convert.FromBase64String(Bridge.Read(provider,900));
     if(n.Length==32){nonce=n;Record("PROVIDER CHALLENGE");}
    }catch(Exception e){Record("PROVIDER CHALLENGE FAIL "+e.Message);}
    if(nonce==null){provider.Dispose();provider=null;}
   }
   // 2) Otherwise fall back to the old cross-session test service, or a local nonce.
   if(provider==null){
    svc=new NamedPipeClientStream(".",Bridge.Name,PipeDirection.InOut,PipeOptions.Asynchronous,TokenImpersonationLevel.Identification);
    try{svc.Connect(180);}catch(TimeoutException){}
    if(svc.IsConnected){
     uint session;
     if(!Bridge.GetNamedPipeServerSessionId(svc.SafePipeHandle,out session)||session!=0)throw new IOException("拒绝非服务会话");
     Bridge.Send(svc,"VERIFY");
     string reply=Bridge.Read(svc,1800);
     if(reply=="DENIED")throw new IOException("服务未允许本轮请求");
     nonce=Convert.FromBase64String(reply);
     if(nonce.Length!=32)throw new InvalidDataException();
     Record("SESSION_0 CHALLENGE");
    }else nonce=PhoneProof.Challenge();
   }
   if(Exchange(s,'K')!="FACELINK-LAB-2")throw new IOException("请启动手机 0.7 服务");
   byte[] packet=new byte[33];packet[0]=(byte)'S';Buffer.BlockCopy(nonce,0,packet,1,32);
   if(send(s,packet,33,0)!=33)throw new IOException("发送失败");
   string proof=ReadLine(s);
   string r=Bridge.Verify(File.ReadAllBytes(@"LoginLab\device.cer"),nonce,proof);
   if(provider!=null){
    try{
     Bridge.Send(provider,proof);
     string verdict=Bridge.Read(provider,2500);
     service=verdict=="OK"?"PROVIDER_ACCEPTED":"PROVIDER_DENIED";
    }catch(Exception e){service="PROVIDER_DENIED";Record("PROVIDER SUBMIT FAIL "+e.Message);}
   }else if(svc!=null&&svc.IsConnected){
    Bridge.Send(svc,proof);
    service=Bridge.Read(svc,2000);
   }
   Record("SIGNED_PHONE_OK "+service);
   return r;
  }finally{
   if(provider!=null)provider.Dispose();
   if(svc!=null)svc.Dispose();
  }
 }
}
