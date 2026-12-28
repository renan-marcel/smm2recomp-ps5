// The PS5 guide's own text (runtime/guide.h), in the menu's two languages: sections, their topics, each topic's lines.
// Written for this port: nothing here is the game's Play Guide. The game has no Portuguese, so its own names stay as
// its English screens show them. Drawn by ui/ps5_menu.mm; the rules: GuideModel.hpp.
#pragma once
#include <stdint.h>

namespace menu_ps5 {
namespace guide {

struct Text { const char *pt, *en; };
enum class Line : uint8_t { Para, Step, Tip, Button };  // (Step: numbered; Button: a button's picture, then what it does)
enum class Btn : uint8_t { None, Cross, Circle, Square, Triangle, L1R1, L2R2, Dpad, LeftStick, RightStick, Options, TouchOptions, Touchpad, TouchCross };
struct Row { Line kind; Text text; Btn btn = Btn::None; };
struct Topic { Text name; const Row *rows; int count; };
struct Section { Text name; const Topic *topics; int count; };

// ---- Create
inline constexpr Row kFirst[] = {
    {Line::Para, {"Monte uma fase simples primeiro. Dá para mudar tudo depois.", "Build a simple course first. You can change everything later."}},
    {Line::Step, {"No menu principal, abra o Course Maker.", "Open Course Maker from the main menu."}},
    {Line::Step, {"Escolha uma peça na barra de cima e coloque-a na tela.", "Pick a part from the bar at the top and place it on the screen."}},
    {Line::Step, {"Escolha o estilo (Game Style) e o tema (Course Theme).", "Choose the Game Style and the Course Theme."}},
    {Line::Step, {"Use Play para testar e volte para ajustar.", "Use Play to test it, then go back and adjust."}},
    {Line::Step, {"Guarde a fase em Save/Load.", "Keep the course with Save/Load."}},
    {Line::Tip, {"Salve com frequência: fechar o jogo perde o que não foi salvo.", "Save often: closing the game loses whatever was not saved."}},
};
inline constexpr Row kParts[] = {
    {Line::Para, {"As peças se dividem em quatro grupos: terreno, itens, inimigos e mecanismos.", "Parts come in four groups: terrain, items, enemies and gizmos."}},
    {Line::Step, {"Abra a busca de peças para ver a lista completa.", "Open the parts search to see the full list."}},
    {Line::Step, {"Troque de roda de peças até achar a que você quer.", "Move between the parts wheels until you find the one you want."}},
    {Line::Step, {"Segure uma peça já colocada para mudar o tipo dela.", "Hold a part you already placed to change its type."}},
    {Line::Tip, {"Algumas peças só existem como variação de outra. A moeda congelada, por exemplo, sai da moeda comum.", "Some parts only exist as a variation of another. The Frozen Coin, for example, comes from a regular Coin."}},
};
inline constexpr Row kCondition[] = {
    {Line::Para, {"Você decide o que o jogador precisa fazer e em quanto tempo.", "You decide what the player must do, and how fast."}},
    {Line::Step, {"No Course Maker, abra Clear Condition.", "In Course Maker, open Clear Condition."}},
    {Line::Step, {"Escolha entre peças, estado do jogador ou ações.", "Choose between parts, the player's status or actions."}},
    {Line::Step, {"Ajuste o limite de tempo em Timer.", "Set the time limit in Timer."}},
    {Line::Step, {"Teste do início: segure o botão de testar para começar da largada.", "Test from the beginning: hold the play button to start from the starting point."}},
};
inline constexpr Row kUpload[] = {
    {Line::Para, {"Antes de enviar, você precisa provar que a fase tem solução.", "Before uploading, you have to prove the course can be cleared."}},
    {Line::Step, {"Salve a fase e abra o Coursebot.", "Save the course and open Coursebot."}},
    {Line::Step, {"Escolha a fase e dê um nome e uma descrição.", "Choose the course and give it a name and a description."}},
    {Line::Step, {"Selecione Upload.", "Select Upload."}},
    {Line::Step, {"Termine a fase quando o jogo pedir.", "Clear the course when the game asks."}},
    {Line::Tip, {"O envio vai para o serviço escolhido na aba Online do menu, não para a Nintendo.", "It goes to the service chosen in the menu's Online tab, not to Nintendo."}},
};
inline constexpr Topic kCreate[] = {
    {{"Primeira fase", "First course"}, kFirst, 7},
    {{"Achar peças", "Finding parts"}, kParts, 5},
    {{"Regras da fase", "Course rules"}, kCondition, 5},
    {{"Enviar uma fase", "Uploading a course"}, kUpload, 6},
};

// ---- Course World
inline constexpr Row kConnect[] = {
    {Line::Para, {"O Course World usa um serviço da comunidade, que você escolhe uma vez.", "Course World uses a community service, which you choose once."}},
    {Line::Step, {"Pressione o touchpad e Options juntos para abrir o menu.", "Press the touchpad and Options together to open the menu."}},
    {Line::Step, {"Na aba Online, escolha o serviço. O recomendado é o OpenCourse World.", "In the Online tab, choose the service. OpenCourse World is the recommended one."}},
    {Line::Step, {"Preencha o domínio e o token de 22 caracteres que você recebeu em opencourse.world.", "Fill in the domain and the 22-character token you got from opencourse.world."}},
    {Line::Step, {"Feche o jogo e abra de novo.", "Close the game and open it again."}},
    {Line::Tip, {"O token é pessoal. Não o mostre em vídeos nem o envie a outras pessoas.", "The token is personal. Do not show it in videos or send it to anyone."}},
};
inline constexpr Row kDownload[] = {
    {Line::Para, {"Uma fase baixada fica no console e pode ser jogada sem internet.", "A downloaded course stays on the console and can be played offline."}},
    {Line::Step, {"Entre em Course World e abra Courses.", "Enter Course World and open Courses."}},
    {Line::Step, {"Escolha uma fase das listas.", "Choose a course from the lists."}},
    {Line::Step, {"Selecione Download.", "Select Download."}},
    {Line::Step, {"Para jogar depois, abra o Coursebot e veja as fases baixadas.", "To play it later, open Coursebot and look at the downloaded courses."}},
};
inline constexpr Row kSearch[] = {
    {Line::Para, {"Cada fase tem um código de nove letras e números, em três grupos.", "Each course has a code of nine letters and numbers, in three groups."}},
    {Line::Step, {"Em Course World, abra Courses e a busca.", "In Course World, open Courses and the search."}},
    {Line::Step, {"Escolha a busca por Course ID.", "Choose the search by Course ID."}},
    {Line::Step, {"Digite o código no teclado do PS5 e confirme.", "Type the code on the PS5 keyboard and confirm."}},
    {Line::Tip, {"Sem o código, a busca detalhada (Detailed Search) filtra por estilo, etiquetas e mais.", "Without a code, Detailed Search filters by Game Style, tags and more."}},
};
inline constexpr Row kTogether[] = {
    {Line::Para, {"Até quatro pessoas jogam no mesmo console, com um controle para cada uma.", "Up to four people can play on one console, with a controller each."}},
    {Line::Step, {"Escolha uma fase no Coursebot ou no Course World.", "Choose a course in Coursebot or Course World."}},
    {Line::Step, {"Selecione Play Together e conecte os controles.", "Select Play Together and connect the controllers."}},
    {Line::Tip, {"O Network Play, pela internet, depende do serviço escolhido na aba Online. Quem o oferece é a Nextendo Network.", "Network Play, over the internet, depends on the service chosen in the Online tab. Nextendo Network is the one that offers it."}},
};
inline constexpr Topic kWorld[] = {
    {{"Conectar", "Connecting"}, kConnect, 6},
    {{"Baixar fases", "Downloading"}, kDownload, 5},
    {{"Buscar por código", "Search by code"}, kSearch, 5},
    {{"Jogar em grupo", "Playing together"}, kTogether, 4},
};

// ---- Controls
inline constexpr Row kPlaying[] = {
    {Line::Para, {"Os botões seguem a posição dos do Switch.", "Buttons follow the position of the Switch ones."}},
    {Line::Button, {"Andar", "Move"}, Btn::LeftStick},
    {Line::Button, {"Também anda; para baixo, agacha", "Also moves; down crouches"}, Btn::Dpad},
    {Line::Button, {"Pular", "Jump"}, Btn::Circle},
    {Line::Button, {"Pular", "Jump"}, Btn::Cross},
    {Line::Button, {"Correr e segurar itens", "Dash and hold items"}, Btn::Square},
    {Line::Button, {"Correr e segurar itens", "Dash and hold items"}, Btn::Triangle},
    {Line::Button, {"Pausar", "Pause"}, Btn::Options},
    {Line::Button, {"Botão - do Switch: no editor, alterna criar e jogar", "The Switch's - button: in the editor, switches making and playing"}, Btn::TouchCross},
    {Line::Tip, {"Os botões de pular e correr podem ser trocados nas configurações do próprio jogo.", "The jump and dash buttons can be changed in the game's own settings."}},
};
inline constexpr Row kMenus[] = {
    {Line::Para, {"Nos menus do jogo, os botões trocam de papel em relação aos do PS5.", "In the game's menus, these buttons are the other way around from the PS5's."}},
    {Line::Button, {"Confirmar", "Confirm"}, Btn::Circle},
    {Line::Button, {"Voltar", "Back"}, Btn::Cross},
    {Line::Tip, {"Prefere trocar os dois? Ligue \"A e B trocados nos menus\" na aba Controles do menu.", "Rather swap the two? Turn on \"A and B swapped in menus\" in the menu's Controls tab."}},
};
inline constexpr Row kPointer[] = {
    {Line::Para, {"O editor foi feito para a tela de toque do Switch. Aqui, um ponteiro faz esse papel.", "The editor was made for the Switch's touch screen. Here, a pointer takes that role."}},
    {Line::Button, {"Mover o ponteiro", "Move the pointer"}, Btn::RightStick},
    {Line::Button, {"Deslizar move; clicar toca na tela", "Slide to move; click to touch the screen"}, Btn::Touchpad},
    {Line::Para, {"Apertar o analógico direito (R3) também toca na tela.", "Pressing the right stick (R3) touches the screen too."}},
    {Line::Tip, {"Não quer o ponteiro? Desligue \"Ponteiro de toque\" na aba Controles do menu.", "Do not want the pointer? Turn off \"Touch pointer\" in the menu's Controls tab."}},
};
inline constexpr Row kMenu[] = {
    {Line::Para, {"Imagem, som, controles, mods e serviço online ficam no menu desta versão.", "Picture, sound, controls, mods and the online service are in this version's menu."}},
    {Line::Button, {"Abrir ou fechar o menu, a qualquer momento", "Open or close the menu, at any time"}, Btn::TouchOptions},
    {Line::Button, {"Trocar de aba", "Change tabs"}, Btn::L1R1},
    {Line::Button, {"Selecionar", "Select"}, Btn::Cross},
    {Line::Tip, {"O que traz o selo \"Reinicia\" só vale depois de reiniciar o jogo.", "Anything marked \"Restart\" only takes effect after the game restarts."}},
};
inline constexpr Topic kControls[] = {
    {{"Jogando", "Playing"}, kPlaying, 10},
    {{"Menus do jogo", "Game menus"}, kMenus, 4},
    {{"Ponteiro", "Pointer"}, kPointer, 5},
    {{"Menu do PS5", "PS5 menu"}, kMenu, 5},
};

// ---- Mods
inline constexpr Row kInstall[] = {
    {Line::Para, {"Mods que trocam arquivos do jogo funcionam sem alterar a sua cópia.", "Mods that replace game files work without changing your copy."}},
    {Line::Step, {"No PC, abra o mod e encontre a pasta romfs.", "On a PC, open the mod and find its romfs folder."}},
    {Line::Step, {"Por FTP, crie uma pasta com o nome do mod em /data/smm2/mods.", "Over FTP, create a folder named after the mod in /data/smm2/mods."}},
    {Line::Step, {"Copie a pasta romfs para dentro dela.", "Copy the romfs folder into it."}},
    {Line::Step, {"Abra o jogo, ligue o mod na aba Mods do menu e reinicie.", "Open the game, turn the mod on in the menu's Mods tab and restart."}},
    {Line::Tip, {"Mods com pasta exefs alteram o código do jogo. Essa parte não é carregada aqui.", "Mods with an exefs folder change the game's code. That part is not loaded here."}},
};
inline constexpr Row kOrder[] = {
    {Line::Para, {"Se dois mods trocam o mesmo arquivo, vale o que está mais abaixo na lista.", "If two mods replace the same file, the one further down the list wins."}},
    {Line::Step, {"Na aba Mods, abra Mods instalados.", "In the Mods tab, open Installed mods."}},
    {Line::Step, {"Use Quadrado e Triângulo para mover um mod na lista.", "Use Square and Triangle to move a mod in the list."}},
    {Line::Step, {"Reinicie o jogo.", "Restart the game."}},
};
inline constexpr Row kBuiltIn[] = {
    {Line::Para, {"Esta versão já traz ajustes que devolvem detalhes do primeiro Super Mario Maker, como o pulo com casco no ar.", "This version already has options that bring back details from the first Super Mario Maker, such as mid-air shell jumps."}},
    {Line::Step, {"Abra a aba Mods do menu.", "Open the menu's Mods tab."}},
    {Line::Step, {"Pare sobre uma opção para ler o que ela faz.", "Stop on an option to read what it does."}},
    {Line::Step, {"Ligue só as que quiser.", "Turn on only the ones you want."}},
    {Line::Tip, {"Trajes e Mario Esquisito precisam de arquivos gerados no PC a partir do seu jogo de Wii U.", "Costumes and Lanky Mario need files made on a PC from your own Wii U game."}},
};
inline constexpr Topic kMods[] = {
    {{"Instalar um mod", "Installing a mod"}, kInstall, 6},
    {{"Ordem dos mods", "Mod order"}, kOrder, 4},
    {{"Ajustes prontos", "Built-in options"}, kBuiltIn, 5},
};

// ---- Help
inline constexpr Row kNoConnect[] = {
    {Line::Para, {"Quase sempre é o serviço, o domínio ou o token.", "It is almost always the service, the domain or the token."}},
    {Line::Step, {"Teste a internet do console.", "Test the console's internet connection."}},
    {Line::Step, {"Na aba Online, confira o domínio e digite o token de novo.", "In the Online tab, check the domain and type the token again."}},
    {Line::Step, {"Feche o jogo e abra de novo: a troca só vale na próxima abertura.", "Close the game and open it again: a change only applies on the next launch."}},
    {Line::Step, {"Se continuar, tente mais tarde: o serviço pode estar fora do ar.", "If it still fails, try later: the service may be down."}},
};
inline constexpr Row kSlow[] = {
    {Line::Para, {"Pequenas travadas podem acontecer na primeira vez que um cenário aparece.", "Short hitches can happen the first time a scene appears."}},
    {Line::Step, {"Na aba Gráficos, diminua a Resolução interna.", "In the Graphics tab, lower the Internal resolution."}},
    {Line::Step, {"Desligue o filtro CRT e a Geração de quadros.", "Turn off the CRT filter and Frame generation."}},
    {Line::Step, {"Ligue o Contador de FPS na aba Depuração para comparar.", "Turn on the FPS counter in the Debug tab to compare."}},
};
inline constexpr Row kFiles[] = {
    {Line::Para, {"Seus arquivos ficam fora da pasta do jogo, então atualizar o jogo não os apaga.", "Your files are kept outside the game's folder, so updating the game does not erase them."}},
    {Line::Para, {"/data/smm2/save: fases, downloads e progresso.", "/data/smm2/save: courses, downloads and progress."}},
    {Line::Para, {"/data/smm2/config: configurações e conta do serviço online.", "/data/smm2/config: settings and the online service's account."}},
    {Line::Para, {"/data/smm2/mods: mods instalados.", "/data/smm2/mods: installed mods."}},
    {Line::Tip, {"Faça cópias da pasta save por FTP, com o jogo fechado. A pasta config guarda seu token: não a compartilhe.", "Back up the save folder over FTP with the game closed. The config folder holds your token: do not share it."}},
};
inline constexpr Row kLanguage[] = {
    {Line::Para, {"O jogo não tem português. Só o menu e este guia têm.", "The game's language and the menu's language are separate."}},
    {Line::Step, {"Na aba Jogo, escolha o Idioma do jogo.", "In the Game tab, choose the Game language."}},
    {Line::Step, {"Em Idioma do menu, escolha português ou inglês. O guia acompanha.", "In Menu language, choose Portuguese or English. The guide follows it."}},
};
inline constexpr Topic kHelp[] = {
    {{"Sem conexão", "No connection"}, kNoConnect, 5},
    {{"Jogo lento", "Slow game"}, kSlow, 4},
    {{"Seus arquivos", "Your files"}, kFiles, 5},
    {{"Idioma", "Language"}, kLanguage, 3},
};

inline constexpr Section kSections[] = {
    {{"Criar", "Create"}, kCreate, 4},
    {{"Course World", "Course World"}, kWorld, 4},
    {{"Controles", "Controls"}, kControls, 4},
    {{"Mods", "Mods"}, kMods, 3},
    {{"Ajuda", "Help"}, kHelp, 4},
};
inline constexpr int kSectionCount = 5;

inline constexpr Text kTitle = {"Guia", "Guide"}, kSectionsHint = {"Seções", "Sections"}, kChoose = {"Escolher", "Choose"},
                      kRead = {"Ler", "Read"}, kScroll = {"Rolar", "Scroll"}, kBack = {"Voltar", "Back"},
                      kLeave = {"Sair", "Leave"}, kLeaveSure = {"De novo para sair", "Again to leave"};

}  // namespace guide
}  // namespace menu_ps5
