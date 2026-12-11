const {chromium}=require('playwright');
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:480,height:820}});
const T=["مصباح_نهاري","مضخة عطلة","جدول الإنارة الليلية","لا إله إلا الله","محطة الضخ 12","Pump 1 مضخة","I0.0","عداد: 25 / 100","(مرحبا) [تجربة]","الساعة 12:30","ء أ إ آ ؤ ئ ة ى","كتابة وقراءة","٠١٢٣ ٤٥٦٧","نسبة 75%","إيقاف التشغيل","پ چ گ ک ی ژ","الإثنين 2026-12-08","فعّال","Q0.3 متوقف","المؤقت T1 = 5.0 ث"];
await p.setContent(`<body style="margin:0;background:#18181b;color:#fff;font-family:'DejaVu Sans';direction:rtl">`+T.map(t=>`<div style="height:40px;line-height:40px;padding:0 10px;font-size:22px;text-align:right">${t}</div>`).join('')+`</body>`);
await p.screenshot({path:'ref.png'});await b.close()})();
