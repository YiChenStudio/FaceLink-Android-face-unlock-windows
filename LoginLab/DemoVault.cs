using System;
using System.IO;
using System.Text;
using System.Security.Cryptography;
using System.Windows.Forms;
using System.Drawing;

partial class Link {
 // Lab only. No input for credentials. The payload is always random.
 sealed class DemoVault {
  readonly string path;
  readonly byte[] context;
  const DataProtectionScope scope=DataProtectionScope.CurrentUser;
  public DemoVault(string file,string sid,byte[] certificate){
   path=file;
   using(var hash=SHA256.Create()){
    string device=Convert.ToBase64String(hash.ComputeHash(certificate));
    context=hash.ComputeHash(Encoding.UTF8.GetBytes("FaceLink.Demo.v1|"+sid+"|"+device));
   }
  }
  public void Create(){
   byte[] sample=Challenge();
   string tmp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
   try{
    var blob=ProtectedData.Protect(sample,context,scope);
    File.WriteAllBytes(tmp,blob);
    File.Move(tmp,path);
   }finally{
    Array.Clear(sample,0,sample.Length);
    if(File.Exists(tmp))File.Delete(tmp);
   }
  }
  public bool Check(){
   if(!File.Exists(path))return false;
   long size=new FileInfo(path).Length;
   if(size<32||size>4096)return false;
   byte[] sample=null;
   try{
    sample=ProtectedData.Unprotect(File.ReadAllBytes(path),context,scope);
    return sample.Length==32;
   }catch(CryptographicException){return false;}
   finally{if(sample!=null)Array.Clear(sample,0,sample.Length);}
  }
 }
 const string VaultFile="FaceLink-demo.dpapi";
 static void InitVault(){
  new DemoVault(VaultFile,Sid(),File.ReadAllBytes("device.cer")).Create();
  TraceLine("DEMO_CREATED");
 }
 static void VaultTests(){
  string p=Path.Combine(Path.GetTempPath(),"FaceLink-"+Guid.NewGuid().ToString("N")+".test");
  try{
   var key=Challenge();string id=Sid();
   var a=new DemoVault(p,id,key);
   Expect(!a.Check());a.Create();
   Expect(new DemoVault(p,id,key).Check());
   Expect(!new DemoVault(p,"wrong-user",key).Check());
   Expect(!new DemoVault(p,id,Challenge()).Check());
   bool refused=false;try{a.Create();}catch(IOException){refused=true;}
   Expect(refused&&a.Check());
   var bytes=File.ReadAllBytes(p);bytes[bytes.Length/2]^=1;File.WriteAllBytes(p,bytes);
   Expect(!a.Check());
   File.Delete(p);Expect(!a.Check());
   TraceLine("DEMO SELFTEST PASS 7");
  }finally{if(File.Exists(p))File.Delete(p);}
 }
 Label vaultLabel;
 Button vaultAction;
 void RefreshVault(string result){
  bool exists=File.Exists(VaultFile);
  vaultLabel.Text=exists?result:"未创建测试数据";
  vaultAction.Text=exists?"删除测试数据":"创建测试数据";
 }
 void AddVaultPanel(){
  vaultLabel=TextRow("",377,46,10,Color.FromArgb(25,46,74));
  vaultLabel.Width=395;
  vaultAction=new Button{Left=440,Top=368,Width=175,Height=42,Font=new Font("Microsoft YaHei UI",10)};
  Controls.Add(vaultAction);RefreshVault("测试数据已保存，等待签名比对");
  vaultAction.Click+=(a,b)=>{
   if(running||armed)return;
   try{
    if(File.Exists(VaultFile)){
     File.Delete(VaultFile);TraceLine("DEMO_DELETED");
    }else InitVault();
    RefreshVault("测试数据已保存，等待签名比对");
   }catch(Exception ex){vaultLabel.Text=ex.Message;}
  };
 }
}
