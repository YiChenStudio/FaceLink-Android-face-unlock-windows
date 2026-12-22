using System;
using System.IO;
using System.Text;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

partial class Link {
 static byte[] Challenge(){
  byte[] nonce=new byte[32];
  using(var rnd=RandomNumberGenerator.Create())rnd.GetBytes(nonce);
  return nonce;
 }
 static string VerifyProof(RSA key,byte[] nonce,string packet){
  int sep=packet.IndexOf('|');
  if(sep<=0||packet.IndexOf('|',sep+1)>=0)throw new InvalidDataException("未收到设备签名");
  string result=packet.Substring(0,sep);
  byte[] signature=Convert.FromBase64String(packet.Substring(sep+1));
  if(!key.VerifyData(SignedData(nonce,result),signature,HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1))
    throw new InvalidDataException("手机签名无效，本次测试已停止");
  return result;
 }
 static byte[] SignedData(byte[] nonce,string text){
  using(var m=new MemoryStream()){
   byte[] prefix=Encoding.ASCII.GetBytes("FaceLink-Lab-v1\n"),data=Encoding.UTF8.GetBytes(text);
   m.Write(prefix,0,prefix.Length);m.Write(nonce,0,nonce.Length);m.Write(data,0,data.Length);return m.ToArray();
  }
 }
 static string SignedRequest(IntPtr s,byte[] nonce,out string signedPacket){
  if(!File.Exists("device.cer"))throw new IOException("尚未绑定设备公钥");
  byte[] certificate=File.ReadAllBytes("device.cer");
  using(var cert=new X509Certificate2(certificate))
  using(var rsa=cert.GetRSAPublicKey()){
   if(rsa==null||rsa.KeySize!=2048)throw new InvalidDataException("设备证书格式不正确");
   if(Exchange(s,'K')!="FACELINK-LAB-2")throw new IOException("请启动手机 0.7 版服务");
   byte[] packet=new byte[33];packet[0]=(byte)'S';Buffer.BlockCopy(nonce,0,packet,1,32);
   if(send(s,packet,packet.Length,0)!=packet.Length)throw new IOException("发送请求失败");
   signedPacket=ReadLine(s);
   string value=VerifyProof(rsa,nonce,signedPacket);
   TraceLine("DEVICE_SIGNATURE_OK");
   return value;
  }
 }
 static void ProofTests(){
  using(var rsa=new RSACng(2048)){
   var n=Challenge();string r="SCREEN_ON NO_FACE 999ms";
   string packet=r+"|"+Convert.ToBase64String(rsa.SignData(SignedData(n,r),HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1));
   Expect(VerifyProof(rsa,n,packet)==r);
   foreach(var mode in new[]{0,1,2}){
    try{VerifyProof(rsa,mode==0?Challenge():n,mode==1?packet.Replace("999","888"):mode==2?r:packet);throw new Exception("negative test failed");}
    catch(InvalidDataException){}
   }
   TraceLine("SIGNATURE SELFTEST PASS 4");
  }
 }
}





