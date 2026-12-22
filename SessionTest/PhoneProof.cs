using System;
using System.IO;
using System.Text;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

internal static class PhoneProof {
 internal static byte[] Challenge(){
  byte[] nonce=new byte[32];
  using(var rnd=RandomNumberGenerator.Create())rnd.GetBytes(nonce);
  return nonce;
 }
 internal static string VerifyProof(RSA key,byte[] nonce,string packet){
  int sep=packet.IndexOf('|');
  if(sep<=0||packet.IndexOf('|',sep+1)>=0)throw new InvalidDataException("未收到设备签名");
  string result=packet.Substring(0,sep);
  byte[] signature=Convert.FromBase64String(packet.Substring(sep+1));
  if(!key.VerifyData(SignedData(nonce,result),signature,HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1))
    throw new InvalidDataException("手机签名无效，本次测试已停止");
  return result;
 }
 internal static byte[] SignedData(byte[] nonce,string text){
  using(var m=new MemoryStream()){
   byte[] prefix=Encoding.ASCII.GetBytes("FaceLink-Lab-v1\n"),data=Encoding.UTF8.GetBytes(text);
   m.Write(prefix,0,prefix.Length);m.Write(nonce,0,nonce.Length);m.Write(data,0,data.Length);return m.ToArray();
  }
 }
}

