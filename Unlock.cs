using System;
using System.IO.Pipes;
using System.Security.Principal;

// Client for the FaceLink Credential Provider (CredentialProvider\FaceLinkCP.cpp).
// The provider runs inside LogonUI on the lock screen and owns the nonce that the
// phone signs; this process only relays bytes.  If the provider is not installed
// the pipe is absent and the watcher keeps its previous local-only behaviour.
partial class Link {
 const string ProviderPipeName="FaceLink.Unlock";

 static NamedPipeClientStream OpenProviderPipe(){
  NamedPipeClientStream p=null;
  try{
   p=new NamedPipeClientStream(".",ProviderPipeName,PipeDirection.InOut,PipeOptions.Asynchronous,TokenImpersonationLevel.Identification);
   try{p.Connect(180);}catch(TimeoutException){}
   if(p.IsConnected)return p;
   p.Dispose();return null;
  }catch(Exception e){
   Record("PROVIDER OPEN FAIL "+e.Message);
   if(p!=null){try{p.Dispose();}catch{}}
   return null;
  }
 }
}
