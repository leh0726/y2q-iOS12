# y2q-iOS12
<p align="left">
  <img src="./IMG_7370.jpeg" height=500>
</p>

Samsung Galaxy S20+ 5G (SM-G986N, 코드명 **y2q**, Snapdragon 865)에서 **iOS 12.4.1 (16G102, iPhone X용)** 을
실행하는 포팅 작업의 도구·패치·문서 모음입니다. 커널은 iOS 16 계열 XNU(8796) 트리에서 빌드한 개발용 커널이고,
부팅은 UEFI(Mu-Silicium 기반) 위에서 자체 XNU 로더(`xnuloader`)가 담당합니다.

> ⚠️ 저장소에는 코드와 문서가 있고, 바로 쓸 수 있는 **부트 이미지와 빌드용 바이너리는
> [Releases](https://github.com/leh0726/y2q-iOS12/releases)** 에 있습니다. Apple의 iOS 시스템 파일은 어디에도 들어 있지
> 않으며, 설치할 때 Apple 서버에서 직접 받아 만듭니다.
> 설치하면 **Android의 userdata 파티션 자리를 통째로 씁니다.** Android로 돌아가려면 Odin으로 전체 펌웨어
> (BL/AP/CP/CSC)를 다시 써야 합니다.

## 현재 상태 (2026-12-13)

### 작동하는 것
| 기능 | 내용 |
|---|---|
| 단독 부팅 | 컴퓨터 없이 휴대폰만으로 iOS 12가 부팅됩니다 (부트 파티션의 이미지가 2초 뒤 커널 시작, 그 2초 안에 볼륨 키를 누르면 USB 명령 모드). |
| 시스템 | iOS 12.4.1 시스템을 내장 UFS의 `darwin` 파티션에서 읽습니다. 커널 자체 UFS 드라이버로 4 KB 343 MB/s, 32 KB 이상 약 1.1 GB/s. |
| 데이터 저장 | `/var`가 플래시의 HFS+ 볼륨(저널링, 219 GB)에 있어 재부팅해도 설정·데이터가 남습니다. |
| 저장 공간 | 설정에서 약 235 GB로 표시됩니다 (Android userdata 자리 전체). |
| 홈 화면·앱 | SpringBoard, 설정, 기본 앱. 첫 설정(Setup) 화면은 건너뜁니다. |
| 터치·버튼 | 터치스크린, 전원·볼륨 버튼, 탭하여 깨우기. |
| 화면 | 화면 끄기/켜기(패널 DSI 명령), 밝기 조절(제어 센터·설정). |
| 언어 | 한국어 UI (시스템 이미지에 한국어 번역을 다시 넣음). 다른 언어도 같은 방법으로 추가 가능. |
| GPU 가속 | Adreno 650이 Mesa(freedreno)로 화면을 그립니다. 60 Hz, 티어링 없음. |
| 키보드 | iPhone X형 키보드 (디바이스 트리 `home-button-type = 2`). |
| 전원 끄기·켜기 | "밀어서 전원 끄기"로 전원이 완전히 꺼지고, 전원 버튼을 길게 눌러 다시 켤 수 있습니다. |
| 배터리 | 잔량·충전 상태 표시. |


### 작동하지 않거나 확인 안 된 것
- **Metal 없음**: 화면은 OpenGL ES로 GPU가 그리지만, 앱이 쓰는 Metal은 아직 없습니다.
- **셀룰러/통화**: 없음 (모뎀 미지원).
- **카메라**: 없음.
- **Wi-Fi**: 커널이 무선 칩(BCM4375)을 켜지만, iOS 12에서 실제 네트워크 접속은 확인되지 않았습니다.
- **소리, 블루투스, 진동, 센서**: 확인 안 됨 / 대부분 없음.
- **App Store, Apple ID, iCloud**: 동작하지 않습니다.
- 부팅 중 `mediaserverd`, `UserEventAgent`가 한 번씩 죽었다가 다시 뜹니다 (사용에는 지장 없음).

## 동작 구조

```
부트 파티션 (Android boot image 형식)
 └ kernel 필드 = gzip(BootShim + UEFI FD + XNUP 페이로드) + DTB
      XNUP: loader.efi, kernel, ramdisk(root12 → md1), resident(flashboot12 → md0), cmdline
UEFI → loader.efi → XNU 커널
 md0 (flashboot12): stage0 launchd → md1(root12)의 init 실행
 init (root_apfs=ufs_darwin): darwin의 시스템 APFS를 /flash에 마운트 → switch root → iOS launchd
 init (var_hfs=ufs_darwin_data): darwin 뒷부분의 HFS+를 /private/var에 마운트
```

UFS LUN 0의 파티션 (4096바이트 블록):

| 영역 | LBA | 내용 |
|---|---|---|
| `darwin` (GPT 항목 38) | 3015168 – 62458874 | 0 – 548175: iOS 시스템 APFS (읽기 전용)<br>2042368 – 끝: `/var` HFS+ (커널은 이 구간만 쓰기 허용) |
| GPT 항목 37 (`userdata`) | — | 삭제됨 |

`darwin`의 위치는 커널과 로더에 박혀 있어서 두 바이너리를 함께 패치합니다 (`patches/`).

## 설치

### 필요한 것
- TWRP가 설치된 SM-G986N, USB 케이블, Odin과 삼성 USB 드라이버가 설치된 윈도우 PC, Mac (MacPorts: `android-platform-tools coreutils flock bash`).
- TWRP를 설치하시려면 OEM 잠금과 부트로더 잠금을 풀으시고,
폰에서 다운로드 모드에 진입하신 뒤, \
https://xdaforums.com/t/s20-s20u-s20-twrp.4677536/ 에서 TWRP 리커버리를 다운로드하셔서 Odin의 AP슬롯에 넣으시고, \
https://eu.dl.twrp.me/gts4lv/vbmeta.tar.html 에서 vbmeta파일을 다운로드하셔서 Odin의 USERDATA 슬롯에 넣으신 뒤, \
Start를 누르시고 볼륨업+전원키를 누른 채로 부팅하시면 TWRP 리커버리로 부팅하실 수 있습니다. \
이때, TWRP 최초 실행 시, Wipe-Format Data에서 초기화를 하신 후, Reboot-Recovery를 하셔야 정상적인 사용이 가능합니다.

- Mac에 Python 3, 디스크 여유 공간 약 15 GB (iOS 루트 파일 시스템 3.5 GB + 풀어 놓은 파일 4.5 GB 등).

### 1. 릴리스 받기
[Releases](https://github.com/leh0726/y2q-iOS12/releases)에서 `y2q-ios12-boot.img`를 받습니다.
부트 이미지를 직접 만들고 싶다면 아래 "직접 빌드"를 보세요.

### 2. 시스템 이미지 만들기 (Apple 서버에서 직접)
```bash
python3 ios12-tools/fetch12.py       # iPhone X 12.4.1 IPSW에서 루트 파일 시스템만 받아 ./rootfs.dmg로 저장 (3.4 GB, 끊기면 다시 실행하면 이어 받음)
hdiutil attach -nobrowse -readonly rootfs.dmg       # /Volumes/PeaceG16G102.D22D221OS
python3 tools/build-system-image.py /Volumes/PeaceG16G102.D22D221OS work
```
`system12/system12-flash.manifest`의 목록(한국어 포함, 34,686개 파일)대로 Apple 파일을 그대로 복사해
`work/system12-flash.apfs`를 만듭니다. 결과 sha256은 `c4b56e39…`여야 합니다 (릴리스의 `SHA256SUMS` 참고).

### 3. 데이터 볼륨 만들기
```bash
tools/make-data-hfs.sh data-hfs.raw     # 219 GB 희소 파일에 빈 HFS+ (실제 디스크 사용은 수백 MB)
```

### 4. 휴대폰에 쓰기 (TWRP)
휴대폰을 TWRP로 켜고 USB로 연결한 뒤:
```bash
tools/install.sh work/system12-flash.apfs data-hfs.raw y2q-ios12-boot.img
```
스크립트가 아래를 순서대로 하고, 매 단계 다시 읽어 확인하며, 하나라도 어긋나면 멈춥니다.
1. 파티션 표: 현재 표를 읽어 `gpt-*-before-install.bin`으로 저장하고, `userdata`(항목 37)를 지우고 그 자리 전체를
   `darwin`(항목 38)으로 만든 표를 씀 → TWRP 재시작 (`tools/make-gpt-big.py`: 삼성 기본 표나 예전에 나눈 표가 아니면 멈춤)
2. 새 `darwin`(sda38) 위치·크기 확인
3. 시스템 이미지를 `darwin` 0번 블록부터 쓰기
4. 데이터 볼륨에서 실제로 쓰인 부분만 블록 2042368부터 쓰기
5. 부트 이미지 쓰기

Step 3에서 오류가 발생해 중단되는 경우가 간혹 있습니다. 케이블을 바꾸고 스크립트를 다시 실행해 주세요.
모든 작업이 완료된 후에는 Reboot-System으로 재부팅해 주시기 바랍니다.

첫 부팅은 `/var`를 채우느라 진행 막대가 오래 보입니다.

### 직접 빌드 (선택)
커널·로더·램디스크는 원래 소스가 유실되어 빌드 결과물만 남아 있고, 이것을 릴리스에 함께 올려 두었습니다
(`build-inputs.tar.gz`):

| 파일 | 내용 |
|---|---|
| `mach.development.bcm2837.noaging.mmio` | XNU 8796 + 포트 드라이버 개발용 커널 (`patches/mmio-patch.py` 적용본) |
| `loader.efi` | XNU 로더 (UEFI 앱) |
| `y2q-usb-loader.img` | UEFI FD(Mu-Silicium 기반) + DTB가 든 부트 이미지 템플릿 |
| `root12-media6.apfs` | 포트 램디스크 (init, 주입 dylib, 드라이버, GPU·Wi-Fi 펌웨어) |
| `root12-gl.apfs` | 위 램디스크 + GPU 가속 라이브러리 (Mesa `libOSMesa`, `libredwood-gl`, `gl=1`을 아는 `libredwood-bb12`) |
| `flashboot12.apfs` | stage0 램디스크 |

```bash
tar xzf build-inputs.tar.gz && cd build-inputs
python3 ../patches/patch-kernel.py mach.development.bcm2837.noaging.mmio kernel.poweroff
python3 ../patches/patch-loader.py loader.efi loader-big-hb.efi
C="sb_delay=8 cpus=8 bootcpu=7 touchscreen=1 max77705=1 wifi=1 allow_legacy_mach_msg=1 old_spawn_args=1 \
task_exc_guard_default=0 old_sandbox=1 accel=0 surface12=1 mp_guard_fatal=0 ipc_control_port_options=0 \
syscfg_stub=1 kern.jetsam_critical_threshold=1 kern.jetsam_delta=1 fb_autorefresh=1 ufs=2 ufs_native=1 \
root_apfs=ufs_darwin ufs_write=1 var_hfs=ufs_darwin_data gpu=1 gl=1 glwait=1"
TEMPLATE=y2q-usb-loader.img PMIC_FIX=1 LOADER=loader-big-hb.efi python3 ../tools/mk-autoboot12.py \
  kernel.poweroff root12-gl.apfs flashboot12.apfs "$C" y2q-ios12-boot.img
```
`root12-gl.apfs`에는 GPU 라이브러리가 이미 들어 있습니다. 직접 빌드하려면 아래 "GPU 가속"을 보세요
(`root12-media6.apfs`와 `gpu=1 gl=1 glwait=1` 없이 만들면 소프트웨어 렌더링입니다).
두 패치 스크립트는 입력의 sha256과 바꿀 바이트를 모두 확인하고, 결과의 sha256도 검증합니다.
`PMIC_FIX=1`은 UEFI 안 `PmicDxeLa.efi`의 전원 버튼 재검사를 끕니다 (없으면 전원 버튼으로 켤 때 바로 꺼짐).
만든 이미지는 gzip 시간 정보만 빼면 릴리스의 이미지와 같습니다.

### 되돌리기
- 부트 이미지만 바꾸기: TWRP에서 `XL_DEVICE=y2q tools/xl restore-boot <이미지>`
- Android로 복구: Odin으로 전체 펌웨어(BL/AP/CP/CSC, PIT 포함) 다시 쓰기.

## GPU 가속
iOS 16 포팅([leh0726/G986N-iOS](https://github.com/leh0726/G986N-iOS))과 같은 방식입니다. CoreAnimation이 OpenGL ES로
그리고, `libredwood-gl.dylib`(`gpu/src/eagl.c`)가 그 호출을 Mesa(freedreno)로 넘겨 Adreno 650이 그립니다.
```bash
git clone https://github.com/leh0726/G986N-iOS ../G986N-iOS     # Mesa 패치와 GPU 드라이버 연결부
gpu/build.sh ../G986N-iOS gpu-work                              # Mac + Xcode, 약 10분
# gpu-work/out/의 두 라이브러리를 램디스크 lib/에, inject/bb12.c로 만든 libredwood-bb12.dylib을 넣고
# root12/root12-gl.manifest로 다시 묶습니다:
#   python3 tools/apfs/mkapfs.py -z --plain fw -o root12-gl.apfs redwood=DIR,manifest=root12/root12-gl.manifest
```
부팅 인자: `gpu=1`(Adreno 켜기) `gl=1`(backboardd가 GL 라이브러리를 불러옴) `glwait=1`(프레임마다 GPU 완료를
기다림, 없으면 티어링) `fb_autorefresh=1`(패널 60 Hz). `glshaders=1`이면 모든 셰이더를 로그에 남깁니다.

## 개발 / 디버깅
- 볼륨 키를 누른 채 부팅하면 로더가 USB 명령 모드가 됩니다. 그 상태에서 다른 커널을 메모리로만 띄울 수 있습니다:
  ```bash
  XL_DEVICE=y2q tools/xl ramdisk flashboot12.apfs     # "uploaded"가 나올 때까지 (이전 실행 정리 중이면 거부됨)
  XL_DEVICE=y2q XL_KERNEL=<kernel> XL_RAMDISK=root12-media6.apfs XL_SECS=99999 XL_CMDLINE="$C" tools/xl run
  XL_DEVICE=y2q tools/xl log          # 실시간 로그
  XL_DEVICE=y2q tools/xl screenshot   # logs/screen.png
  ```
- 커널의 일반 `printf`는 커널이 로더로 돌아올 때만 로그에 나옵니다. 실시간으로 보려면 `loader_log_line()`을
  호출하게 패치합니다 (전원 끄기 문제를 이렇게 찾았습니다 — `docs/NOTES.md` 참고).
- TWRP에서 `tools/twrp-check-sys12.sh`: 데이터 볼륨 HFS+ 헤더 확인 (`WRITE_SYS=1`이면 시스템 이미지도 다시 씀).
- `tools/hfs-head.py`: HFS+ 볼륨 헤더(쓰기 횟수, 정상 해제 여부 등) 출력.
- `ios12-tools/`: 공유 캐시 디스어셈블, 크래시 주소 심볼화, ObjC 메서드 이름 찾기 등.

## 디렉터리
| 경로 | 내용 |
|---|---|
| `patches/` | 커널·로더 바이너리 패치 (`patch-kernel.py`, `patch-loader.py`, `mmio-patch.py`) |
| `tools/` | 설치 스크립트, 시스템 이미지·부트 이미지·GPT·데이터 볼륨 생성, APFS 생성기 `apfs/mkapfs.py`, USB 로더 드라이버 `xl` |
| `gpu/` | GPU 가속: Mesa·GL 라이브러리 빌드 스크립트, `eagl.c`, iOS 12 OpenGLES 표 확인 도구 |
| `system12/` | 시스템 이미지 파일 목록(매니페스트)과 포트의 데모 앱 |
| `inject/` | iOS 프로세스에 주입하는 dylib 소스 (backboardd: 화면·밝기·패널 끄기, 터치, SpringBoard 등) |
| `root12/` | 포트 램디스크의 설정 (`inject.conf`, `var.skel`, LaunchDaemons) |
| `ios12-tools/` | iOS 12 펌웨어 받기·풀기, 디버깅 도구 |
| `docs/NOTES.md` | 작업 기록 전체 (발견한 문제와 해결 과정, 오프셋, 해시) |

## 관련 저장소
- [leh0726/G986N-iOS](https://github.com/leh0726/G986N-iOS) — 이전(iOS 16) 포팅과 공용 도구 (2026-10-25까지).
