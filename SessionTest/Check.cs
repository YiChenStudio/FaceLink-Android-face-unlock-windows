using System;
using System.IO.Pipes;
using System.Security.Principal;
class Check {
 static int Main(){
  foreach(string c in new[]{"CHECK","VERIFY"}){
   using(var p=new NamedPipeClientStream(".",Bridge.Name,PipeDirection.InOut,PipeOptions.Asynchronous,TokenImpersonationLevel.Identification)){
    p.Connect(3000);
    uint session;
    if(!Bridge.GetNamedPipeServerSessionId(p.SafePipeHandle,out session)||session!=0)return 2;
    Bridge.Send(p,c);
    string reply=Bridge.Read(p,2000);
    Console.WriteLine(c+" -> "+reply);
    if(reply!=(c=="CHECK"?"READY":"DENIED"))return 3;
   }
  }
  return 0;
 }
}
