# 01 字符实时渲染器（Windows, C）

将视频按帧转为灰度，再按阈值渲染为仅由 `0` 和 `1` 组成的字符画，并以接近实时的速度在控制台播放；程序内置 8-bit 音频播放并以音频时钟同步视频。也提供 `--demo` 演示模式，无需 ffmpeg 可自检。

## 功能

- 从本地视频文件实时渲染为 0/1 字符画
- 指定输出宽高与 fps
- 反相显示开关（`invert=1`）
- 控制台无闪烁播放（复用光标、整帧输出）
- `--demo` 演示模式（无需 ffmpeg）

## 先决条件

- Windows 10/11 命令行（PowerShell）
- 已安装 [ffmpeg](https://ffmpeg.org/) 并添加到 PATH（用于读取视频并输出灰度原始帧）
- C 编译器（任选其一）：
  - MSVC（Visual Studio 开发者命令提示，或安装 "使用 C++ 的桌面开发" 工作负载）
  - MinGW-w64（`gcc`）

## 编译

在项目目录（含 `main.c`）下打开 PowerShell：

- 使用 MSVC（cl）：

```powershell
cl /O2 /EHsc main.c winmm.lib /Fe:Ascii01.exe
```

- 使用 MinGW（gcc）：

```powershell
gcc -O2 -std=c11 -Wall -Wextra -o Ascii01.exe main.c -lwinmm
```

生成的可执行文件为 `Ascii01.exe`。

## 运行

- 演示模式（无需 ffmpeg）：

```powershell
./Ascii01.exe --demo 120 60 15
```

- 从视频渲染（含 8-bit 音频）：

```powershell
./Ascii01.exe "your_video.mp4" 120 60 15 0
```

参数说明：

- `width`（默认 120）：每行字符数
- `height`（默认 60）：行数
- `fps`（默认 15）：目标帧率（程序会节流；也对 ffmpeg 使用 `-re` 模式）
- `invert`（默认 0）：`1` 为反相显示（亮为 `0`，暗为 `1`）

## 一键启动脚本

无需记忆编译与参数，直接使用脚本：

- PowerShell：

```powershell
./run.ps1 --demo 120 60 15 0
./run.ps1 ".\your_video.mp4" 120 60 15 0
./run.ps1 --badapple 120 60 15 0   # 指定播放 BadApple.mp4（在当前目录）
./run.ps1                          # 无参数时，若存在 BadApple.mp4 将默认播放
```

- CMD 或双击：

```bat
run.bat --demo 120 60 15 0
run.bat "your_video.mp4" 120 60 15 0
```

脚本会：

- 自动检测并优先使用 gcc（或回退 cl）编译 `main.c` 为 `Ascii01.exe`（仅在需要时）
- 视频模式下检查 `ffmpeg` 可用性
- 将参数转交可执行程序并启动

### 音频（程序内集成，8-bit）

- 程序内部通过 ffmpeg 管道获取 `u8/mono/22050Hz` 的 PCM 流，使用 Windows waveOut 播放；视频帧基于 `waveOutGetPosition` 的音频进度做同步，尽量保持观感一致。
- 若不需要音频，可在命令后追加 `--noaudio` 交给可执行程序关闭音频：

```powershell
./Ascii01.exe ".\your_video.mp4" 120 60 15 0 --noaudio
```

若目录中存在 `BadApple.mp4`：

- 无参执行 `./run.ps1` 将默认播放该文件（分辨率与帧率取默认或你传入的参数）
- 使用 `--badapple` 可显式指定播放该文件，也可在后面追加分辨率与帧率参数

## 常见问题

- 提示无法启动 ffmpeg：请确认 `ffmpeg` 命令在 PowerShell 中可用（`ffmpeg -version`）
- 输出挤在一起或换行错位：请把控制台窗口调到足够大，或减小 `width`/`height`
- 播放过慢：降低 `width`/`height` 或 `fps`，控制台渲染主要受输出带宽限制

## 技术实现

- 通过 `ffmpeg -hide_banner -loglevel error -nostdin -re -i <file> -vf "fps=W,scale=WxH,format=gray" -f rawvideo -pix_fmt gray -` 将灰度帧以 `rawvideo` 写到 stdout
- 程序使用 `_popen` 以二进制模式读取每帧 `W*H` 字节，按阈值（127）映射到 `0`/`1`，组装带换行的整帧字符串，通过 `WriteConsoleA` 一次性输出
- 使用 Win32 控制台 API 隐藏光标并将光标移回左上角以避免闪烁

## 许可证

本示例仅用于学习与演示，按需自行修改使用。
