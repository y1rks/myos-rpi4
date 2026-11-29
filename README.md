# MyOS

Raspberry Pi 4 Model B（1 GB）向けの学習用ベアメタルOSです。CとAArch64アセンブリで実装し、Raspberry PiのファームウェアからmicroSDカード上のカーネルを直接起動します。

現行のv0.8開発版は、HDMIにシェルを表示し、PiのUSB-A端子に接続したキーボードで操作できます。USB-UARTからも同じシェルを操作でき、起動ログやデバイスの診断に使えます。

## ビルド

Apple Silicon MacでHomebrewのLLVMとLLDを使います。

```sh
brew install llvm lld
./build.sh
```

SDカードにコピーするファイルは `build/kernel8.img` です。シンボル付きの `build/kernel.elf` は逆アセンブルなどの調査に使えます。生成物はすべて `build/` に出力されます。

## microSDカードからの起動

1. FAT形式の起動パーティションに、Pi 4用の起動ファームウェア（`start4.elf`、`fixup4.dat`、`bcm2711-rpi-4-b.dtb`、`overlays/disable-bt.dtbo`）を用意します。動作確認済みのカードがあれば、そのファームウェアを使えます。
2. Piの電源を切り、カードの起動パーティションのルートに `build/kernel8.img` を `kernel8.img` としてコピーします。`config.txt` には以下を設定し、カードを安全に取り出します。
3. USBキーボードをPiにつなぎ、モニターをUSB-C電源端子に近い **HDMI0** につなぎます。モニターを先に点けて入力を選んでから、Piの電源を入れます。
4. HDMIに `USB KEYBOARD: READY` と `MYOS>` が表示されたら、キーボードで `help` を入力してEnterを押します。

```ini
arm_64bit=1
kernel=kernel8.img
enable_uart=1
dtoverlay=disable-bt
init_uart_clock=48000000
enable_gic=1
```

ファームウェア段階の起動ログもUARTで取得する場合は `uart_2ndstage=1` を追加します。

## シェルのコマンド

| コマンド | 動作 |
| --- | --- |
| `help`、`version` | コマンド一覧、ビルドのバージョンを表示 |
| `echo <text>`、`clear` | 文字列を表示、画面を消去 |
| `uptime`、`ticks` | 起動後の秒数、タイマー割り込みの回数を表示 |
| `meminfo`、`memtest` | カーネル内ページプールの使用状況、自己テストの結果を表示 |
| `mmuinfo` | MMUの有効状態と恒等マッピングの範囲を表示 |
| `usbinfo` | PCIeのリンク状態とVL805の機器IDを表示 |
| `usbstart` | xHCIの接続ポートを表示し、USBキーボードを再検索 |

実機では、`echo Hello` の結果がHDMIに出ること、`memtest` が `PASS` を返すこと、数秒空けて実行した `ticks` の値が増えることを確認できます。

USBキーボードはUS配列で扱います。Piの内蔵USB 2.0ハブを含めて2段まで探索します。HIDのブートプロトコルと、一部のレポート記述子に対応しています。HDMIのビットマップフォントでは英小文字も大文字の字形で表示されます。

## UARTでの診断

3.3 VのUSB-UARTアダプターを使います。PiのGPIO14（物理ピン8、TX）をアダプターのRXへ、GPIO15（物理ピン10、RX）をTXへ接続し、GND（物理ピン6）を共有します。電源線は接続しません。

```sh
screen /dev/cu.usbserial-0001 115200
```

デバイス名はMac上の実際の値に置き換えます。画面が虹色のままなら、HDMI0を使い、モニターを起動前に点けてから試してください。UARTに `HDMI console:` のエラーが出た場合、シェルから `clear` でHDMI初期化を再試行できます。キーボード未検出時は、接続を確認してUARTから `usbstart` を実行します。

## ソースの見どころ

| ソース | 仕組み |
| --- | --- |
| [start.S](start.S)、[vectors.S](vectors.S)、[irq.c](irq.c) | ARMコアの起動、EL1への移行、例外ベクタ、GICとタイマー割り込み |
| [mmu.c](mmu.c)、[memory.c](memory.c) | 4 KiB変換グラニュールによる恒等マッピング、カーネル内の256 KiBページプール |
| [mailbox.c](mailbox.c)、[framebuffer.c](framebuffer.c) | VideoCoreへのフレームバッファ要求、文字描画、改行とスクロール |
| [pcie.c](pcie.c)、[xhci.c](xhci.c)、[hid_keyboard.c](hid_keyboard.c) | VL805の初期化、USB機器の認識、HIDレポートのデコード |
| [shell.c](shell.c)、[uart.c](uart.c) | USBとUARTの入力、コマンドの実行、HDMIとUARTへの出力 |

MMUは低位1 GiBを通常メモリとして、周辺機器・PCIe・xHCIのレジスタ範囲をデバイスメモリとして恒等マッピングします。CPUキャッシュは無効です。`meminfo` に出る64ページはカーネルが確保した専用プールの容量です。
