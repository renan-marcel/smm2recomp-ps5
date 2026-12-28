#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
mod check;
use check::{Paths,Report,State};
use eframe::egui::{self,Align,Color32 as Color,RichText as Text,Ui,Vec2};
use rfd::FileDialog;
use std::{path::{Path,PathBuf},sync::mpsc,time::{Instant,Duration}};

const GOLD:Color=Color::from_rgb(255,206,13);
const INK:Color=Color::from_rgb(69,31,34);
const WINE:Color=Color::from_rgb(96,29,34);
const NAVY:Color=Color::from_rgb(41,41,68);
const BODY:Color=Color::from_rgb(235,233,223);
const GREEN:Color=Color::from_rgb(20,106,78);
const RED:Color=Color::from_rgb(166,44,31);
const WHITE:Color=Color::WHITE;
const TABS:[&str;3]=["Arquivos","Opções do jogo","Destino"];
const SOURCE:[&str;5]=["Super Mario Maker 2","Chaves do Switch","Firmware do Switch","Super Mario Maker 1 · Wii U","Salvar em"];
const OPTIONS:[&str;5]=["Desafio 100 Mario (SMM1)","Todas as dificuldades abertas","Trajes do Cogumelo Misterioso","Mario Esquisito","Letras do título do SMM1"];
const STEPS:[&str;8]=["Conferir ferramentas e arquivos","Extrair o jogo 3.0.3","Preparar dados da firmware","Preparar arquivos do SMM1","Gerar o código","Compilar módulos","Ligar e assinar","Montar a pasta"];
const DELAYS:[f32;8]=[0.75,1.1,0.9,0.95,1.1,3.6,0.8,0.9];
#[derive(PartialEq,Eq,Clone,Copy)]
enum View{Edit,Running,Cancelled,Done,Failed}
#[derive(PartialEq,Eq,Clone,Copy)]
enum Popup{Reset,Stop,Exit}
struct Builder{
    badge:egui::TextureHandle, first_load:bool, target:Option<usize>,
    paths:Paths, reports:Option<[Report;5]>,pending:Option<mpsc::Receiver<[Report;5]>>,
    tab:usize,options:[bool;5],reset:bool,screen:View,dialog:Option<Popup>,step:usize,
    since:Instant,details:bool,fail:bool
}
fn action(ui:&mut Ui,label:&str,color:Color,fg:Color,enabled:bool)->bool{
    ui.add_enabled(enabled,egui::Button::new(Text::new(label).size(16.).color(fg))
        .fill(color).stroke(egui::Stroke::NONE).rounding(9.).min_size(Vec2::new(84.,35.))).clicked()
}
fn light(ui:&mut Ui,label:&str)->bool{action(ui,label,BODY,INK,true)}
fn panel(fill:Color,margin:f32)->egui::Frame{egui::Frame::none().fill(fill).inner_margin(margin).rounding(14.)}
fn show_path(ui:&mut Ui,p:&Path){
    ui.add(egui::Label::new(Text::new(p.to_string_lossy()).color(NAVY).size(15.)).wrap());
}
fn note(ui:&mut Ui,r:Option<&Report>){
    let (fg,msg)=match r{
        Some(Report(State::Ok,s))=>(GREEN,format!("OK  ·  {s}")),
        Some(Report(State::Error,s))=>(RED,format!("Corrigir  ·  {s}")),
        Some(Report(State::Warning,s))=>(Color::from_rgb(138,83,0),format!("Atenção  ·  {s}")),
        Some(Report(State::Optional,s))=>(NAVY,s.clone()),
        None=>(NAVY,"Conferindo…".to_string())
    };
    ui.label(Text::new(msg).size(15.).color(fg));
}
fn project()->PathBuf{
    for start in [std::env::current_exe().ok().and_then(|p|p.parent().map(Path::to_path_buf)),std::env::current_dir().ok()].into_iter().flatten(){
        for p in start.ancestors().take(8){
            if p.join("builder").is_dir()||p.join("Rom").is_dir(){return p.to_path_buf()}
        }
    }
    std::env::current_dir().unwrap_or_default()
}
impl Builder{
    fn new(cc:&eframe::CreationContext<'_>)->Self{
        let mut fonts=egui::FontDefinitions::default();
        fonts.font_data.insert("Nunito".into(),egui::FontData::from_static(include_bytes!("../assets/Nunito_700Bold.ttf")).into());
        fonts.families.get_mut(&egui::FontFamily::Proportional).unwrap().insert(0,"Nunito".into());
        cc.egui_ctx.set_fonts(fonts);
        let mut visuals=egui::Visuals::light();visuals.override_text_color=Some(INK);
        visuals.selection.bg_fill=GOLD;cc.egui_ctx.set_visuals(visuals);
        let icon=image::load_from_memory(include_bytes!("../assets/Settings.png"))
            .expect("Ícone interno inválido").into_rgba8();
        let pixels=egui::ColorImage::from_rgba_unmultiplied([icon.width() as usize,icon.height() as usize],icon.as_raw());
        let badge=cc.egui_ctx.load_texture("settings",pixels,egui::TextureOptions::LINEAR);
        let mut app=Self{badge,first_load:true,target:None,paths:Paths::discover(&project()),reports:None,pending:None,tab:0,options:[true,true,false,false,false],reset:false,screen:View::Edit,dialog:None,step:0,since:Instant::now(),details:false,fail:false};
        app.scan();app
    }
    fn scan(&mut self){
        self.reports=None;
        let (tx,rx)=mpsc::channel();self.pending=Some(rx);
        let p=self.paths.clone();
        std::thread::spawn(move||{let _=tx.send(check::check(&p));});
    }
    fn poll(&mut self,ctx:&egui::Context){
        if let Some(rx)=self.pending.as_ref(){
            let r=match rx.try_recv(){
                Ok(r)=>r,
                Err(mpsc::TryRecvError::Empty)=>{ctx.request_repaint_after(Duration::from_millis(50));return},
                Err(mpsc::TryRecvError::Disconnected)=>std::array::from_fn(|_|Report(State::Error,"Falha na verificação. Tente novamente.".to_owned()))
            };
            self.pending=None;self.reports=Some(r);self.first_load=false;
            if !self.extra_enabled(){self.options[2..].fill(false)}
        }
    }
    fn extra_enabled(&self)->bool{
        self.paths.extra.is_some()&&self.reports.as_ref().is_some_and(|r|r[3].0!=State::Error)
    }
    fn first_error(&self)->Option<usize>{
        self.reports.as_ref()?.iter().position(|r|r.0==State::Error)
    }
    fn append(&mut self,src:Vec<PathBuf>){
        for p in src{if !self.paths.game.contains(&p){self.paths.game.push(p)}}
        self.scan()
    }
    fn card(&mut self,ui:&mut Ui,id:usize){
        let card=panel(WHITE,16.).show(ui,|ui|{
            ui.set_min_width(ui.available_width());
            ui.horizontal_wrapped(|ui|{
                panel(GOLD,6.).show(ui,|ui|{ui.label(Text::new(format!(" {:02} ",if id==4{6}else{id+1})).size(16.));});
                ui.label(Text::new(SOURCE[id]).size(21.));
                if id==3{ui.label(Text::new("Opcional").color(NAVY).size(14.));}
            });
            ui.add_space(4.);
            if id==0{
                ui.horizontal_wrapped(|ui|{
                    if light(ui,"Adicionar arquivos"){
                        if let Some(paths)=FileDialog::new().add_filter("Jogo",&["nsp","xci","nsz","xcz"]).pick_files(){self.append(paths)}
                    }
                    if light(ui,"Adicionar pasta"){if let Some(p)=FileDialog::new().pick_folder(){self.append(vec![p])}}
                    ui.label("Ou arraste o jogo para a janela.");
                });
                let mut remove=None;
                for (i,p) in self.paths.game.iter().enumerate(){
                    ui.horizontal(|ui|{if ui.small_button("Remover").clicked(){remove=Some(i)} show_path(ui,p);});
                }
                if let Some(i)=remove{self.paths.game.remove(i);self.scan()}
            }else{
                let prev:Option<PathBuf>=(match id{1=>&self.paths.keys,2=>&self.paths.firmware,3=>&self.paths.extra,_=>&self.paths.out}).clone();
                if let Some(ref p)=prev{show_path(ui,p)}
                let mut next=prev.clone();
                ui.horizontal_wrapped(|ui|{
                    if id==1{
                        if light(ui,"Escolher prod.keys"){if let Some(p)=FileDialog::new().add_filter("Keys",&["keys"]).pick_file(){next=Some(p)}}
                    }else{
                        if id==3&&light(ui,"Arquivo WUX"){if let Some(p)=FileDialog::new().add_filter("Wii U",&["wux"]).pick_file(){next=Some(p)}}
                        if light(ui,"Escolher pasta"){if let Some(p)=FileDialog::new().pick_folder(){next=Some(p)}}
                    }
                    if prev.is_some()&&light(ui,"Limpar"){next=None}
                });
                if next!=prev{
                    match id{1=>self.paths.keys=next,2=>self.paths.firmware=next,3=>{self.paths.extra=next;self.paths.wii_keys=None;self.options[2..].fill(false)},_=>self.paths.out=next}
                    self.scan()
                }
                if id==3&&check::wux(&self.paths){
                    if light(ui,"Chaves do Wii U · keys.txt"){if let Some(p)=FileDialog::new().add_filter("Chaves",&["txt"]).pick_file(){self.paths.wii_keys=Some(p);self.scan()}}
                    if let Some(p)=self.paths.wii_keys.as_ref(){show_path(ui,p)}
                }
            }
            note(ui,self.reports.as_ref().map(|r|&r[id]));
        });
        if self.target==Some(id){card.response.scroll_to_me(Some(Align::Center));self.target=None}
        ui.add_space(9.);
    }
    fn edit(&mut self,ui:&mut Ui){
        match self.tab{
            0=>{
                if ui.available_width()>900.{
                    ui.columns(2,|cols|{self.card(&mut cols[0],0);self.card(&mut cols[0],3);self.card(&mut cols[1],1);self.card(&mut cols[1],2);});
                }else{for i in 0..4{self.card(ui,i)}}
            },
            1=>{
                let extra=self.extra_enabled();
                ui.label(Text::new("05   Opções iniciais").size(24.));
                for (i,label) in OPTIONS.iter().enumerate(){
                    panel(WHITE,13.).show(ui,|ui|{
                        ui.set_min_width(ui.available_width());
                        ui.add_enabled(i<2||extra,egui::Checkbox::new(&mut self.options[i],Text::new(*label).size(19.)));
                        if i>=2&&!extra{ui.label("Escolha o SMM1 na aba Arquivos para testar.");}
                    });ui.add_space(5.);
                }
                ui.label("As escolhas são temporárias. A integração futura preservará o smm2mods.ini que já existir no PS5.");
            },
            _=>{
                self.card(ui,4);
                panel(WHITE,16.).show(ui,|ui|{
                    ui.set_min_width(ui.available_width());
                    if let Some(ref p)=self.paths.out{ui.label("Pasta prevista");show_path(ui,&p.join("SMMP20001"))}
                    let mut reset=self.reset;
                    if ui.checkbox(&mut reset,"Refazer tudo do zero").changed(){
                        if reset{self.dialog=Some(Popup::Reset)}else{self.reset=false}
                    }
                    ui.label("Apenas simula um preparo limpo. Nenhum arquivo será apagado.");
                    ui.checkbox(&mut self.fail,"Testar um erro de firmware na simulação");
                });
            }
        }
    }
    fn start(&mut self){
        if self.reports.is_none()||self.first_error().is_some(){return}
        self.step=0;self.since=Instant::now();self.screen=View::Running;self.details=false;
    }
    fn tick(&mut self,ctx:&egui::Context){
        if self.screen!=View::Running{return}
        ctx.request_repaint_after(Duration::from_millis(32));
        if self.dialog.is_some(){return}
        if self.since.elapsed().as_secs_f32()>=DELAYS[self.step]{
            if self.step==2&&self.fail{self.screen=View::Failed;return}
            self.step+=1;
            if self.step==3&&self.paths.extra.is_none(){self.step+=1}
            if self.step==STEPS.len(){self.screen=View::Done}
            self.since=Instant::now();
        }
    }
    fn progress(&mut self,ui:&mut Ui){
        panel(WHITE,20.).show(ui,|ui|{
            ui.set_min_width(ui.available_width());
            let (title,desc)=match self.screen{
                View::Failed=>("Falha simulada · Firmware","A firmware de teste está incompleta. Tentar de novo simula a correção."),
                View::Cancelled=>("Simulação cancelada","As suas escolhas foram mantidas."),
                View::Done=>("Simulação concluída","Nenhum pacote foi criado. A geração real depende da integração com build.py."),
                _=>("Simulando preparo de SMMP20001","Progresso ilustrativo. Nenhum arquivo será alterado.")
            };
            ui.label(Text::new(title).size(27.));ui.label(desc);ui.add_space(14.);
            for (i,label) in STEPS.iter().enumerate(){
                let (status,ink)=if i==3&&self.paths.extra.is_none(){("Ignorada",NAVY)}
                else if i<self.step{("OK",GREEN)}
                else if i==self.step&&self.screen==View::Failed{("Erro",RED)}
                else if i==self.step&&self.screen==View::Running{("Agora",WINE)}
                else{("—",NAVY)};
                ui.label(Text::new(format!("{:02}    {label}   ·   {status}",i+1)).size(18.).color(ink));
                if i==self.step&&self.screen==View::Running{
                    let part=(self.since.elapsed().as_secs_f32()/DELAYS[i]).min(1.);
                    let text=if i==5{format!("{} / 908 · {:.0}%",(part*908.) as u32,part*100.)}else{format!("{:.0}%",part*100.)};
                    ui.add(egui::ProgressBar::new(part).fill(GOLD).text(text));
                }
            }
            if self.details{
                ui.separator();ui.label(if self.reset{"Detalhes · simulação do zero"}else{"Detalhes · simulação incremental"});
                for (i,s) in STEPS.iter().take(self.step.min(8)).enumerate(){
                    if i!=3||self.paths.extra.is_some(){ui.monospace(format!("OK   {s}"));}
                }
                if self.screen==View::Failed{ui.monospace("NO_FIRMWARE · teste local");}
            }
        });
    }
}
impl eframe::App for Builder{
    fn update(&mut self,ctx:&egui::Context,_frame:&mut eframe::Frame){
        if self.first_load && self.since.elapsed() < Duration::from_millis(180) {
            ctx.request_repaint();
        } else { self.poll(ctx) }
        self.tick(ctx);
        if self.first_load{
            egui::CentralPanel::default().frame(egui::Frame::none().fill(GOLD)).show(ctx,|ui|{
                ui.add_space((ui.available_height()/2.-100.).max(0.));
                ui.vertical_centered(|ui|{
                    ui.image((self.badge.id(),Vec2::splat(80.)));
                    ui.label(Text::new("SMM2 para PS5").size(32.));
                    ui.label("Conferindo as pastas do projeto…");
                    ui.spinner();
                });
            });
            return
        }
        if self.screen==View::Running&&ctx.input(|i|i.viewport().close_requested()){
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);self.dialog=Some(Popup::Exit)
        }
        if self.screen==View::Edit&&self.dialog.is_none(){
            let dropped=ctx.input(|i|i.raw.dropped_files.iter().filter_map(|f|f.path.clone()).collect::<Vec<_>>());
            if !dropped.is_empty(){self.tab=0;self.append(dropped)}
        }
        let enabled=self.dialog.is_none();
        egui::TopBottomPanel::top("header").frame(egui::Frame::none().fill(GOLD).inner_margin(18.)).show(ctx,|ui|{
            let area=ui.max_rect();
            for i in 0..(area.width()/25.) as i32{
                if i%2==0{ui.painter().rect_filled(egui::Rect::from_min_size(area.left_top()+Vec2::new(i as f32*25.,-18.),Vec2::splat(25.)),0.,Color::from_white_alpha(32));}
            }
            ui.horizontal_wrapped(|ui|{
                ui.image((self.badge.id(),Vec2::splat(49.)));
                ui.label(Text::new("SMM2 para PS5").size(32.));
                ui.label(Text::new("   BUILDER   /   PRÉVIA LOCAL").color(WINE).size(16.));
            });
            ui.add_space(10.);
            if self.screen==View::Edit{
                ui.horizontal_wrapped(|ui|{
                    for (i,t) in TABS.iter().enumerate(){
                        let selected=self.tab==i;
                        if action(ui,t,if selected{WINE}else{WHITE},if selected{WHITE}else{INK},enabled){self.tab=i}
                    }
                    if action(ui,"Verificar",NAVY,WHITE,enabled&&self.pending.is_none()){self.scan()}
                });
            }
        });
        egui::TopBottomPanel::bottom("footer").frame(egui::Frame::none().fill(WHITE).inner_margin(16.)).show(ctx,|ui|{
            ui.add_enabled_ui(enabled,|ui|{
                if self.screen==View::Edit{
                    let error=self.first_error();
                    let ready=self.pending.is_none()&&error.is_none();
                    if self.pending.is_some(){ui.horizontal(|ui|{ui.spinner();ui.label("Conferindo arquivos locais…");});}
                    else if let Some(i)=error{
                        if ui.link(format!("Corrigir · {} · {}",SOURCE[i],self.reports.as_ref().unwrap()[i].1)).clicked(){self.tab=if i==4{2}else{0};self.target=Some(i)}
                    }else{let n=self.reports.as_ref().map(|rs|rs.iter().filter(|r|r.0==State::Warning).count()).unwrap_or(0);
                        ui.label(format!("Checagem concluída · {n} aviso(s). Simulação sem gerar arquivos."));}
                    ui.add_space(4.);
                    ui.with_layout(egui::Layout::right_to_left(Align::Center),|ui|{
                        if action(ui,"Simular preparo de SMMP20001",WINE,WHITE,ready){self.start()}
                    });
                }else{
                    ui.horizontal_wrapped(|ui|{
                        if light(ui,"Detalhes"){self.details=!self.details}
                        if self.screen==View::Running{
                            if action(ui,"Cancelar",WINE,WHITE,true){self.dialog=Some(Popup::Stop)}
                        }else{
                            if light(ui,"Voltar às escolhas"){self.screen=View::Edit;self.scan()}
                            if self.screen==View::Failed&&action(ui,"Tentar de novo",WINE,WHITE,true){self.fail=false;self.start()}
                        }
                    });
                }
            });
        });
        egui::CentralPanel::default().frame(egui::Frame::none().fill(BODY).inner_margin(18.)).show(ctx,|ui|{
            ui.add_enabled_ui(enabled,|ui|{
                egui::ScrollArea::vertical().id_salt(("body",self.tab,self.screen==View::Edit)).auto_shrink([false,false]).show(ui,|ui|{
                    if self.screen==View::Edit{self.edit(ui)}else{self.progress(ui)}
                });
            });
        });
        if let Some(popup)=self.dialog{
            egui::Window::new("Confirmação").anchor(egui::Align2::CENTER_CENTER,Vec2::ZERO).collapsible(false).resizable(false).show(ctx,|ui|{
                ui.label(match popup{Popup::Reset=>"Simular a reconstrução do zero? Nenhum dado será apagado.",Popup::Stop=>"Cancelar esta simulação?",Popup::Exit=>"Cancelar a simulação e sair?"});
                ui.horizontal(|ui|{
                    if light(ui,"Voltar"){self.dialog=None}
                    if action(ui,"Confirmar",WINE,WHITE,true){
                        self.dialog=None;
                        if popup==Popup::Reset{self.reset=true}else{self.screen=View::Cancelled}
                        if popup==Popup::Exit{ctx.send_viewport_cmd(egui::ViewportCommand::Close)}
                    }
                });
            });
        }
    }
}
fn main()->eframe::Result<()>{
    let native=eframe::NativeOptions{viewport:egui::ViewportBuilder::default().with_inner_size([1100.,780.]).with_min_inner_size([620.,540.]),..Default::default()};
    eframe::run_native("SMM2 para PS5 · Builder",native,Box::new(|cc|Ok(Box::new(Builder::new(cc)))))
}
