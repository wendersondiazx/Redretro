# RedretroVhid

Driver de kernel (KMDF 1.33 + Virtual HID Framework) que cria até 4 controles virtuais no Windows.
O Redretro lê o controle físico, aplica o perfil do jogo e manda o resultado para cá. Para o jogo,
é um gamepad HID comum: 16 botões, hat, dois analógicos e dois gatilhos. Vibração que o jogo
envia para o controle virtual volta para o app, que repassa ao controle físico.

## Arquivos

- `RedretroVhid/driver.c`: o driver inteiro (descriptor HID, IOCTLs, criação dos pads via VHF).
- `RedretroVhid/RedretroVhidPublic.h`: o contrato com o app (GUID da interface, IOCTLs, formato do report).
  É o único header que o app inclui.
- `RedretroVhid/RedretroVhid.inf`: instala como dispositivo raiz `Root\RedretroVirtualGamepad`, com `vhf` de lower filter.
- `build-driver.ps1`: compila, gera o catálogo e assina com um certificado de teste.

## Protocolo

O app abre a interface `{66F2DDB2-88D3-4D3C-A4F7-92A86D4C3301}` e usa:

| IOCTL | Entrada | Saída | |
|---|---|---|---|
| `GET_VERSION` | | `ULONG` | versão do protocolo (2) |
| `PLUGIN` | `ULONG` slot | | liga o pad 0..3 |
| `UNPLUG` | `ULONG` slot | | desliga o pad |
| `SUBMIT_REPORT` | `REDRETRO_SUBMIT` | | estado atual do pad |
| `WAIT_RUMBLE` | `ULONG` slot | `REDRETRO_RUMBLE` | fica pendente até o jogo mandar vibração |

Cada pad pertence ao handle que o ligou. Fechar o handle (ou o app cair) desliga os pads dele.

## Compilar

Precisa do Visual Studio com C++ e do WDK 10.0.26100 instalado em `C:\Program Files (x86)\Windows Kits\10`.

```powershell
powershell -ExecutionPolicy Bypass -File driver\build-driver.ps1
```

Sai tudo em `driver\package\`. Na primeira vez o script cria o certificado
`CN=Redretro Test Signing (Wenderson Dias)` no repositório do usuário atual. Só o `.cer` público
vai para o pacote; a chave privada não sai da máquina.

## Instalar

Pelo app: **Ajustes → Controle virtual → Instalar driver**. Ele pede permissão de administrador e:

1. adiciona `RedretroTest.cer` em Root e TrustedPublisher da máquina;
2. liga o test signing (`bcdedit /set testsigning on`) se ainda estiver desligado;
3. cria o dispositivo raiz e instala o INF.

Depois disso, reinicie o PC. O Secure Boot precisa estar desligado na BIOS/UEFI, senão o Windows
não deixa ligar o test signing.

Para desfazer: **Remover driver** no app e, se quiser, `bcdedit /set testsigning off` num terminal de administrador.

## Limites (sem enrolação)

- É uma build de teste. Para rodar com Secure Boot ligado e sem test signing, o driver precisa de um
  certificado EV e da assinatura de atestação da Microsoft (Partner Center).
- Jogos com anti-cheat de kernel (Valorant, Fortnite e afins) costumam recusar rodar com test signing ligado.
- O controle é HID/DirectInput. Jogos que só aceitam XInput não vão enxergá-lo diretamente; nesse caso
  use a Steam Input por cima.
- O controle físico continua visível para o jogo. Para evitar entrada dobrada, esconda o físico com o
  [HidHide](https://github.com/nefarius/HidHide).
- O VID/PID é o 1209:0001 do pid.codes, reservado para testes.
