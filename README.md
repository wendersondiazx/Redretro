# Redretro

Programa pra Windows que junta seus jogos num lugar só e deixa você montar um perfil de botões
pra cada um. Ele lê controle de Xbox e de PlayStation, mostra tudo que você aperta ao vivo em cima
da foto do controle de verdade, e tem um driver próprio que cria um controle virtual no Windows
com o perfil do jogo já aplicado.

Feito por Wenderson Dias, em C++20 com Qt 6.

![DualSense no laboratório de controles](docs/preview-ps5.png)

## O que ele faz

- **Biblioteca**: acha os jogos da Steam e da Epic sozinho, e você pode adicionar qualquer `.exe`.
  Dá pra favoritar, filtrar por loja e abrir o jogo por ali.
- **Perfis por jogo**: cada jogo tem o seu mapeamento (16 botões). Exporta e importa em JSON.
  Com um jogo aberto, `Shift + R` traz o Redretro direto no perfil dele.
- **Controles suportados**:
  - Xbox One e Xbox Series (e qualquer controle XInput), com botão Guide, vibração e nível de bateria;
  - DualShock 3, DualShock 4 e DualSense lidos direto pelo HID, por cabo ou Bluetooth,
    com vibração no DS4 e no DualSense (só por cabo por enquanto).
- **Laboratório de controles**: foto real de cada modelo (PS3, PS4, PS5, Xbox One, Xbox Series).
  O botão apertado acende, o analógico se mexe na foto, os gatilhos mostram a porcentagem
  e, passando o mouse, aparece o nome de cada botão.
- **Controle virtual**: com o driver instalado, o Redretro cria um gamepad HID no Windows e manda pra
  ele o seu controle físico já com o perfil do jogo que está em foco. Vibração do jogo volta pro controle físico.
- Aviso discreto quando um jogo conhecido abre, ícone na bandeja, início com o Windows, português e inglês.

![Xbox Series com gatilhos e botões apertados](docs/preview-xbox.png)

## Baixar

Pegue o `.zip` na página de [Releases](https://github.com/wendersondiazx/Redretro/releases),
extraia em qualquer pasta e abra o `Redretro.exe`. Não precisa instalar nada pra usar a biblioteca,
os perfis e o laboratório.

O controle virtual precisa do driver, veja abaixo.

## Driver (controle virtual)

O driver fica em [`driver/`](driver/). É um driver KMDF + Virtual HID Framework escrito do zero,
sem ViGEm, sem vJoy e sem depender de XInput.

**Atenção:** a build atual é assinada com certificado de teste. Pra funcionar:

1. desligue o Secure Boot na BIOS/UEFI;
2. no Redretro, vá em **Ajustes → Controle virtual → Instalar driver** (pede administrador;
   ele confia no certificado, liga o test signing e instala o dispositivo);
3. reinicie o PC e marque **Ativar controle virtual**.

Com test signing ligado o Windows mostra uma marca d'água no canto da tela, e jogos com anti-cheat
de kernel podem não abrir. Pra desfazer: **Remover driver** e `bcdedit /set testsigning off`.

O controle virtual é HID (DirectInput / Raw Input / SDL). Jogos que só falam XInput não vão vê-lo
diretamente; a Steam Input resolve isso. Pra não ter entrada dobrada (físico + virtual), esconda o
físico com o [HidHide](https://github.com/nefarius/HidHide).

Detalhes do protocolo e de como compilar estão em [`driver/README.md`](driver/README.md).

## Compilar

Precisa de:

- Visual Studio 2026 com "Desenvolvimento para desktop com C++"
- CMake 3.24 ou mais novo
- Qt 6.5+ para MSVC x64 (uso o 6.12)

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH="C:/Qt/6.12.0/msvc2022_64"
cmake --build build --config Release
```

O executável sai em `build\Release\` já com as DLLs do Qt (o `windeployqt` roda no fim do build).
Se `driver\package\` existir, o pacote do driver é copiado para `build\Release\driver\`.

O driver é compilado à parte, com o WDK:

```powershell
powershell -ExecutionPolicy Bypass -File driver\build-driver.ps1
```

Para gerar o instalador, compile `installer\Redretro-Setup.iss` no Inno Setup depois do build.

## Organização do código

| Pasta / arquivo | O que tem |
|---|---|
| `src/main.cpp` | entrada, instância única, splash, opções de linha de comando |
| `src/main_window.*` | as cinco telas do app |
| `src/controller_art.*` | a foto do controle e os efeitos ao vivo |
| `src/controller_backend.cpp` | leitura de XInput e HID (DS3, DS4, DualSense), vibração |
| `src/virtual_pad.*` | instalação do driver, perfil → controle virtual, thread que alimenta o driver |
| `src/game_detector.cpp` | jogo em foco, Steam e Epic |
| `src/profile_store.cpp` | perfis em `%APPDATA%\Redretro\profiles` |
| `driver/` | o driver RedretroVhid |
| `tools/asset_tool.cpp` | ferramenta que usei pra recortar as fotos dos controles (`cmake --build build --target redretro_assets`) |
| `assets/controllers/` | as fotos recortadas, os originais e os contornos usados no recorte |

Pra conferir os efeitos de todos os controles sem ter os controles em mãos:

```powershell
Redretro.exe --render-art C:\temp\previews
```

## Créditos das fotos

As fotos dos controles vêm do Wikimedia Commons e estão sob CC BY-SA. Autores: Alphathon (DualShock 3),
DavidLoveXbox (DualShock 4 e Xbox One), Chris Woodrich (DualSense) e uKER (Xbox Series). Links e licenças
em [`assets/controllers/CREDITS.md`](assets/controllers/CREDITS.md). As imagens de prévia em `docs/` são
derivadas dessas fotos e seguem a mesma licença.

PlayStation, DualShock, DualSense e Xbox são marcas dos seus donos. O Redretro não tem ligação com a Sony
nem com a Microsoft.

## Licença

Código sob a licença MIT, veja [LICENSE](LICENSE). As fotos dos controles têm a licença própria indicada acima.
