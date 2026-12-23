package local.facelink.test;

// Sample the central 60% of the NV21 luminance plane. No image data is retained.
final class ExposureGate {
 int count,previous=-1,stable;
 boolean ready(byte[] data,int width,int height){
  if(++count>=10)return true;
  if(data==null||width<16||height<16||data.length<(long)width*height){
   stable=0;previous=-1;return false;
  }
  int sum=0,clipped=0;
  for(int j=0;j<12;j++){
   int row=((height*(17+4*j))/80)*width;
   for(int i=0;i<12;i++){
    int y=data[row+(width*(17+4*i))/80]&255;
    sum+=y;
    if(y<=20||y>=232)clipped++;
   }
  }
  int mean=sum/144;
  if(mean<45||mean>210||clipped>36){previous=-1;stable=0;return false;}
  stable=previous>=0&&Math.abs(mean-previous)<=6?stable+1:0;
  previous=mean;
  return count>=4&&stable>=2;
 }
}
