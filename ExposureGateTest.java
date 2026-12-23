package local.facelink.test;
class ExposureGateTest {
 static int first(int... levels){
  ExposureGate g=new ExposureGate();
  byte[] a=new byte[640*480*3/2];
  for(int i=0;i<10;i++){
   java.util.Arrays.fill(a,(byte)levels[i%levels.length]);
   if(g.ready(a,640,480))return i+1;
  }
  throw new AssertionError();
 }
 public static void main(String[] args){
  if(first(100)!=4||first(18)!=10||first(235)!=10||first(100,150)!=10||first(0,35,62,94,97,96)!=6)throw new AssertionError();
  ExposureGate g=new ExposureGate();
  byte[] a=new byte[320*240];
  java.util.Arrays.fill(a,0,a.length/2,(byte)235);
  for(int i=1;i<=10;i++)if(g.ready(a,320,240)!=(i==10))throw new AssertionError();
  System.out.println("Exposure tests OK");
 }
}
