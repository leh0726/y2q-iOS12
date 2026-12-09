# y2q-iOS12

Samsung Galaxy S20+ 5G (SM-G986N, 코드명 **y2q**, Snapdragon 865)에서 **iOS 12.4.1 (16G102, iPhone X용)** 을
실행하는 포팅 작업의 도구·패치·문서 모음입니다. 커널은 iOS 16 계열 XNU(8796) 트리에서 빌드한 개발용 커널이고,
부팅은 UEFI(Mu-Silicium 기반) 위에서 자체 XNU 로더(`xnuloader`)가 담당합니다.

> ⚠️ 이 저장소에는 **코드와 문서만** 있습니다. Apple의 iOS 파일, Samsung/Qualcomm 펌웨어, 그리고 커널·로더
> 바이너리는 들어 있지 않습니다(재배포 불가이거나, 원본 소스가 유실되어 빌드 결과물만 남아 있음 — 아래 참고).
> 설치하면 **Android의 userdata 파티션 자리를 통째로 씁니다.** Android로 돌아가려면 Odin으로 전체 펌웨어
> (BL/AP/CP/CSC)를 다시 써야 합니다.

## 현재 상태 (2026-12-09)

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
| 전원 끄기 | "밀어서 전원 끄기"로 전원이 완전히 꺼집니다. |
| 배터리 | 잔량·충전 상태 표시. |

### 방금 고쳤고 아직 기기에서 확인하지 않은 것
- **키보드 모양**: 홈 버튼 아이폰용 키보드(낮고 작음)로 뜨던 문제 → 로더의 디바이스 트리에 `home-button-type = 2` 추가.
- **전원 버튼으로 켜기**: 전원을 끈 뒤 전원 버튼으로 켜면 바로 다시 꺼지던 문제 → UEFI `PmicDxeLa.efi`의 전원 버튼
  재검사 제거 (Windows 포팅 때와 같은 수정).

### 작동하지 않거나 확인 안 된 것
- **GPU 가속 없음**: 화면은 소프트웨어로 그립니다(`accel=0`). 설정 앱 밝기 슬라이더처럼 무거운 화면은 느립니다.
- **화면 크기**: 그림이 1440×3200 패널 중 왼쪽 위 1125×2436(iPhone X 크기)에만 나옵니다.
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
- TWRP가 설치된 SM-G986N, USB 케이블, Mac (MacPorts: `android-platform-tools coreutils flock bash`).
- TWRP를 설치하시려면 OEM 잠금과 부트로더 잠금을 풀으시고,
폰에서 다운로드 모드에 진입하신 뒤, \
https://xdaforums.com/t/s20-s20u-s20-twrp.4677536/ 에서 TWRP 리커버리를 다운로드하셔서 Odin의 AP슬롯에 넣으시고, \
https://eu.dl.twrp.me/gts4lv/vbmeta.tar.html 에서 vbmeta파일을 다운로드하셔서 Odin의 USERDATA 슬롯에 넣으신 뒤, \
Start를 누르시고 볼륨업+전원키를 누른 채로 부팅하시면 TWRP 리커버리로 부팅하실 수 있습니다. \
이떄, TWRP 최초 실행 시, Wipe-Format Data에서 초기화를 하신 후, Reboot-Recovery를 하셔야 정상적인 사용이 가능합니다.

- **이 저장소에 없는 빌드 결과물** — 원래 소스(Windows/WSL)는 유실되었고 결과물만 남아 있습니다:
  - 커널 `mach.development.bcm2837.noaging.mmio` (sha256 `80e51e5d…`) — XNU 8796 + 포트 드라이버 빌드에
    `patches/mmio-patch.py`를 적용한 것.
  - `loader.efi` (sha256 `e69a8652…`), USB 로더 부트 이미지 `out/y2q-usb-loader.img` (UEFI FD + DTB 템플릿).
  - 램디스크 `root12-media6.apfs`(포트의 init·도구), `flashboot12.apfs`(stage0).
  - APFS 이미지 생성 도구 `mkapfs.py` ([leh0726/G986N-iOS](https://github.com/leh0726/G986N-iOS)의 `tools/apfs/`).
- iOS 12.4.1 (16G102) iPhone X 펌웨어의 루트 파일 시스템 — Apple CDN에서 직접 받습니다:
  `ios12-tools/fetch12.py` (IPSW 전체를 받지 않고 `rootfs.dmg`만 HTTP range로 받음).

### 1. 바이너리 패치
```bash
python3 patches/patch-kernel.py mach.development.bcm2837.noaging.mmio kernel.poweroff
python3 patches/patch-loader.py loader.efi loader-big-hb.efi
```
두 스크립트는 입력의 sha256과 바꿀 바이트를 모두 확인하고, 결과의 sha256도 검증합니다.

### 2. 시스템 이미지
1. `rootfs.dmg`를 받아 마운트하고, 시스템을 풀어 놓은 트리(`system12-tree`)와 매니페스트를 만듭니다
   (`ios12-tools/unpack_apfs.py`, 원래 RAM용으로 영어만 남긴 선택 목록 기반).
2. 한국어 등 언어 추가: `python3 ios12-tools/add-localizations.py /Volumes/<rootfs> system12-tree system12-flash.manifest`
3. `mkapfs.py -z -o system12-flash.apfs System=system12-tree,manifest=system12-flash.manifest`
   (데이터 볼륨이 시작하는 2,042,368 블록 = 약 7.8 GB보다 작아야 합니다. 현재 548,176 블록).

### 3. 데이터 볼륨과 파티션 표 (Mac)
```bash
tools/make-data-hfs.sh data-hfs.raw          # 219 GB 희소 파일에 HFS+ 생성
# TWRP에서 읽은 GPT 앞/뒤 8블록으로 새 표 생성
python3 tools/make-gpt-big.py gpt-head.bin gpt-tail.bin gpt-big/
```

### 4. 부트 이미지
```bash
C="sb_delay=8 cpus=8 bootcpu=7 touchscreen=1 max77705=1 wifi=1 allow_legacy_mach_msg=1 old_spawn_args=1 \
task_exc_guard_default=0 old_sandbox=1 accel=0 surface12=1 mp_guard_fatal=0 ipc_control_port_options=0 \
syscfg_stub=1 kern.jetsam_critical_threshold=1 kern.jetsam_delta=1 fb_autorefresh=0 ufs=2 ufs_native=1 \
root_apfs=ufs_darwin ufs_write=1 var_hfs=ufs_darwin_data"
PMIC_FIX=1 LOADER=loader-big-hb.efi python3 tools/mk-autoboot12.py \
  kernel.poweroff root12-media6.apfs flashboot12.apfs "$C" out/y2q-autoboot12.img
```
`PMIC_FIX=1`은 UEFI 안 `PmicDxeLa.efi`의 전원 버튼 재검사를 끕니다 (없으면 전원 버튼으로 켤 때 바로 꺼짐).

### 5. 휴대폰에 쓰기 (TWRP)
`tools/install-big12.sh`가 아래를 순서대로 하고, 매 단계 다시 읽어 확인하며, 하나라도 어긋나면 멈춥니다.
스크립트 안의 파일 경로를 자신의 것으로 맞춘 뒤 TWRP에 들어간 상태에서 실행합니다.
1. 휴대폰의 GPT가 예상한 표인지 확인 후 GPT 블록 4개 쓰기 → TWRP 재부팅
2. 새 `darwin`(sda38) 위치·크기 확인
3. 시스템 이미지를 `darwin` 0번 블록부터 쓰기
4. 데이터 볼륨에서 실제로 쓰인 부분(4곳, 약 300 MB)만 블록 2042368부터 쓰기
5. 부트 이미지 쓰기(`xl restore-boot`) → 재부팅

첫 부팅은 `/var`를 채우느라 진행 막대가 오래 보입니다.

### 되돌리기
- 부트 이미지만 바꾸기: TWRP에서 `XL_DEVICE=y2q tools/xl restore-boot <이미지>`
- Android로 복구: Odin으로 전체 펌웨어(BL/AP/CP/CSC, PIT 포함) 다시 쓰기.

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
| `tools/` | 부트 이미지 생성, 설치 스크립트, GPT·데이터 볼륨 생성, USB 로더 드라이버 `xl` |
| `inject/` | iOS 프로세스에 주입하는 dylib 소스 (backboardd: 화면·밝기·패널 끄기, 터치, SpringBoard 등) |
| `root12/` | 포트 램디스크의 설정 (`inject.conf`, `var.skel`, LaunchDaemons) |
| `ios12-tools/` | iOS 12 펌웨어 받기·풀기, 디버깅 도구 |
| `docs/NOTES.md` | 작업 기록 전체 (발견한 문제와 해결 과정, 오프셋, 해시) |

## 관련 저장소
- [leh0726/G986N-iOS](https://github.com/leh0726/G986N-iOS) — 이전(iOS 16) 포팅과 공용 도구 (2026-10-25까지).
