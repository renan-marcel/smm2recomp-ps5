const fs=require('node:fs'),path=require('node:path');
const root=path.join(__dirname,'..');
const asset=(name,enc)=>fs.readFileSync(path.join(root,'assets',name),enc);
const html=fs.readFileSync(path.join(__dirname,'Builder.html'),'utf8')
  .replace('@@FONT@@',asset('Nunito_700Bold.ttf','base64'))
  .replace('@@ICON@@',asset('Settings.png','base64'))
  .replace('@@LICENSE@@',()=>asset('OFL.txt','utf8'));
fs.writeFileSync(path.join(root,'Previa-Builder-PS5.html'),html);
