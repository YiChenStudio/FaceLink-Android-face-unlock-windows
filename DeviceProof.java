package local.facelink.test;

import android.content.Context;
import android.security.keystore.*;
import android.util.Base64;
import java.io.*;
import java.security.*;
import java.nio.charset.StandardCharsets;

final class DeviceProof {
 private static final String ALIAS="FaceLink.Lab.Device.1";
 private static KeyStore store() throws Exception {
  KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);return ks;
 }
 static synchronized String prepare(Context ctx)throws Exception{
  KeyStore ks=store();
  if(!ks.containsAlias(ALIAS)){
   KeyPairGenerator gen=KeyPairGenerator.getInstance("RSA","AndroidKeyStore");
   gen.initialize(new KeyGenParameterSpec.Builder(ALIAS,KeyProperties.PURPOSE_SIGN|KeyProperties.PURPOSE_VERIFY)
    .setKeySize(2048).setDigests(KeyProperties.DIGEST_SHA256)
    .setSignaturePaddings(KeyProperties.SIGNATURE_PADDING_RSA_PKCS1).build());
   gen.generateKeyPair();
  }
  byte[] cert=ks.getCertificate(ALIAS).getEncoded();
  File dir=ctx.getExternalFilesDir(null);
  if(dir==null)throw new IOException();
  try(FileOutputStream out=new FileOutputStream(new File(dir,"FaceLink-public.cer"))){out.write(cert);}
  StringBuilder id=new StringBuilder();
  for(byte b:MessageDigest.getInstance("SHA-256").digest(cert))id.append(String.format("%02X",b&255));
  return id.substring(0,16);
 }
 static String sign(byte[] challenge,String result)throws IOException{
  try{
   Signature signature=Signature.getInstance("SHA256withRSA");
   signature.initSign((PrivateKey)store().getKey(ALIAS,null));
   signature.update("FaceLink-Lab-v1\n".getBytes(StandardCharsets.US_ASCII));
   signature.update(challenge);
   signature.update(result.getBytes(StandardCharsets.UTF_8));
   return result+"|"+Base64.encodeToString(signature.sign(),Base64.NO_WRAP);
  }catch(Exception e){throw new IOException("signature failed",e);}
 }
}
