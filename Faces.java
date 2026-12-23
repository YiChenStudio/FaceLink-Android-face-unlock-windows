package local.facelink.test;
import android.content.Context;
import android.security.keystore.*;
import java.io.*;
import java.security.KeyStore;
import java.nio.ByteBuffer;
import java.util.Locale;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;
import org.opencv.core.*;
import org.opencv.objdetect.*;
import org.opencv.imgproc.Imgproc;

final class Faces {
 private static FaceDetectorYN detector;
 private static FaceRecognizerSF recognizer;
 private static final String KEY="facelink.sface.v1";
 static File template(Context c){return new File(c.getNoBackupFilesDir(),"owner.bin");}
 private static String model(Context c,String name)throws Exception{
  File f=new File(c.getFilesDir(),name);
  if(!f.exists()){
   File tmp=new File(c.getFilesDir(),name+".part");
   try(InputStream in=c.getAssets().open(name); FileOutputStream out=new FileOutputStream(tmp)){
    byte[] buf=new byte[65536];int n;
    while((n=in.read(buf))>0)out.write(buf,0,n);
   }
   if(!tmp.renameTo(f))throw new IOException("model");
  }
  return f.getPath();
 }
 private static KeyStore store()throws Exception{
  KeyStore s=KeyStore.getInstance("AndroidKeyStore");s.load(null);return s;
 }
 static synchronized void erase(Context c)throws Exception{
  store().deleteEntry(KEY);
  File f=template(c);if(f.exists()&&!f.delete())throw new IOException();
 }
 private static void save(Context c,float[] x)throws Exception{
  KeyGenerator g=KeyGenerator.getInstance("AES","AndroidKeyStore");
  g.init(new KeyGenParameterSpec.Builder(KEY,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
    .setBlockModes("GCM").setEncryptionPaddings("NoPadding").build());
  Cipher enc=Cipher.getInstance("AES/GCM/NoPadding");enc.init(Cipher.ENCRYPT_MODE,g.generateKey());
  ByteBuffer b=ByteBuffer.allocate(512);for(float v:x)b.putFloat(v);
  File tmp=new File(c.getNoBackupFilesDir(),"owner.tmp");
  try(FileOutputStream out=new FileOutputStream(tmp)){out.write(enc.getIV());out.write(enc.doFinal(b.array()));}
  if(!tmp.renameTo(template(c)))throw new IOException();
 }
 private static int preferred;
 static synchronized void prepare(Context c)throws Exception{
  if(recognizer==null){
   System.loadLibrary("opencv_java4");
   Core.setNumThreads(2);
   detector=FaceDetectorYN.create(model(c,"face_detection_yunet_2023mar.onnx"),"",new Size(320,320),0.82f,0.3f,100);
   recognizer=FaceRecognizerSF.create(model(c,"face_recognition_sface_2021dec.onnx"),"");
  }
 }
 static synchronized String run(Context c,byte[] data,int w,int h,int angle,boolean enroll)throws Exception{
  if(enroll==template(c).exists())return enroll?"ALREADY_ENROLLED":"NO_TEMPLATE";
  prepare(c);
  Mat raw=new Mat(h+h/2,w,CvType.CV_8UC1),bgr=new Mat(),small=new Mat(),img=new Mat(),faces=new Mat(),aligned=new Mat(),feat=new Mat();
  try{
   raw.put(0,0,data);Imgproc.cvtColor(raw,bgr,Imgproc.COLOR_YUV2BGR_NV21);
   double scale=640.0/Math.max(w,h);
   Imgproc.resize(bgr,small,new Size(Math.round(w*scale),Math.round(h*scale)));
   int[] order={0,180,90,270};
   if(!enroll)for(int i=1;i<4;i++)if(order[i]==preferred){order[i]=0;order[0]=preferred;break;}
   for(int offset:order){
    int a=(angle+offset)%360;
    if(a==0)small.copyTo(img);else Core.rotate(small,img,a==90?0:a==180?1:2);
    detector.setInputSize(img.size());detector.detect(img,faces);
    if(faces.empty())continue;
    if(faces.rows()!=1)return "MULTIPLE";
    if(faces.get(0,2)[0]<72)return "TOO_FAR";
    recognizer.alignCrop(img,faces,aligned);
    double brightness=Core.mean(aligned).val[1];
    android.util.Log.i("FLQuality",String.format(Locale.US,"rotation=%d light=%.0f width=%.0f confidence=%.3f",a,brightness,faces.get(0,2)[0],faces.get(0,14)[0]));
    if(brightness<25||brightness>240)return "BAD_FRAME";
    recognizer.feature(aligned,feat);
    if(feat.total()!=128)throw new IOException("feature");
    Core.normalize(feat,feat);
    float[] x=new float[128];feat.get(0,0,x);
    double norm=0;for(float v:x)norm+=v*v;
    if(!(norm>0.99&&norm<1.01))return "BAD_FRAME";
    if(enroll){save(c,x);return "ENROLLED";}
    byte[] iv=new byte[12],ciphertext=new byte[528];
    try(DataInputStream in=new DataInputStream(new FileInputStream(template(c)))){
     in.readFully(iv);in.readFully(ciphertext);
    }
    Cipher dec=Cipher.getInstance("AES/GCM/NoPadding");
    dec.init(Cipher.DECRYPT_MODE,store().getKey(KEY,null),new GCMParameterSpec(128,iv));
    ByteBuffer b=ByteBuffer.wrap(dec.doFinal(ciphertext));
    double score=0;for(float v:x)score+=v*b.getFloat();
    if(score>=0.50)preferred=offset;
    return String.format(Locale.US,"%s %.3f",score>=0.50?"MATCH":"REJECT",score);
   }
   return "NO_FACE";
  }finally{for(Mat m:new Mat[]{raw,bgr,small,img,faces,aligned,feat})m.release();}
 }
}
