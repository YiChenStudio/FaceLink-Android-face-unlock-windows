using System;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Threading.Tasks;
using System.Security.Cryptography.X509Certificates;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
internal static class Bridge {
 internal const string Name="FaceLink.SessionTest.01";
 [DllImport("kernel32",SetLastError=true)] internal static extern bool GetNamedPipeClientSessionId(SafePipeHandle handle,out uint session);
 [DllImport("kernel32",SetLastError=true)] internal static extern bool GetNamedPipeServerSessionId(SafePipeHandle handle,out uint session);
 internal static string Read(Stream stream,int ms){
  var task=Task.Run(delegate{
   StringBuilder line=new StringBuilder();
   while(line.Length<1024){
    int c=stream.ReadByte();if(c==10)return line.ToString();
    if(c<32||c>126)throw new InvalidDataException();
    line.Append((char)c);
   }
   throw new InvalidDataException();
  });
  if(!task.Wait(ms))throw new TimeoutException();
  return task.Result;
 }
 internal static void Send(Stream stream,string text){
  byte[] buf=Encoding.ASCII.GetBytes(text+"\n");
  stream.Write(buf,0,buf.Length);stream.Flush();
 }
 internal static string Verify(byte[] bytes,byte[] nonce,string packet){
  using(var cert=new X509Certificate2(bytes))
  using(var key=cert.GetRSAPublicKey()){
   if(key==null||key.KeySize!=2048)throw new InvalidDataException();
   return PhoneProof.VerifyProof(key,nonce,packet);
  }
 }
}
