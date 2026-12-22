package local.facelink.test;
class VerifyRetryTest {
 static int checks;
 static void check(boolean b){if(!b)throw new AssertionError(checks);checks++;}
 public static void main(String[] args){
  for(String result:new String[]{"NO_FACE","TOO_FAR","BAD_FRAME","REJECT 0.432"}){
   for(int n=1;n<=4;n++)check(VerifyRetry.again('V',result,n,1000)==(n<4));
   check(!VerifyRetry.again('E',result,1,100));
   check(!VerifyRetry.again('V',result,1,6400));
  }
  for(String result:new String[]{"MATCH 0.500","MULTIPLE","NO_TEMPLATE","TIMEOUT","ERROR","BUSY"})
   check(!VerifyRetry.again('V',result,1,100));
  System.out.println(checks+" checks passed");
 }
}
