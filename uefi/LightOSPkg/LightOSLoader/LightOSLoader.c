/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
/* EDK II removable-media front end for LightOS. */
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#define SPLASH_MAX_BYTES (32U * 1024U * 1024U)
#define SPLASH_MAX_FRAMES 120U

typedef struct {
  UINT32 Magic;       /* 'LSP1' */
  UINT32 LogoWidth;
  UINT32 LogoHeight;
  UINT32 AnimWidth;
  UINT32 AnimHeight;
  UINT32 FrameCount;
  UINT32 FrameDelayMs;
} LIGHTOS_SPLASH_HEADER;

static UINT32 ReadLe32(CONST UINT8 *P) {
  return (UINT32)P[0] | ((UINT32)P[1] << 8) |
         ((UINT32)P[2] << 16) | ((UINT32)P[3] << 24);
}

static EFI_STATUS ReadFile(EFI_FILE_PROTOCOL *Root, CONST CHAR16 *Path,
                           VOID **Data, UINTN *Size) {
  EFI_STATUS Status;
  EFI_FILE_PROTOCOL *File = NULL;
  EFI_FILE_INFO *Info = NULL;
  UINTN InfoSize = 0;
  UINTN ReadSize;
  Status = Root->Open(Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR(Status)) return Status;
  InfoSize = SIZE_OF_EFI_FILE_INFO + 256;
  Status = gBS->AllocatePool(EfiBootServicesData, InfoSize, (VOID **)&Info);
  if (EFI_ERROR(Status)) { File->Close(File); return Status; }
  Status = File->GetInfo(File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (EFI_ERROR(Status) || Info->FileSize > SPLASH_MAX_BYTES) {
    gBS->FreePool(Info); File->Close(File);
    return EFI_ERROR(Status) ? Status : EFI_BAD_BUFFER_SIZE;
  }
  *Size = (UINTN)Info->FileSize;
  gBS->FreePool(Info);
  Status = gBS->AllocatePool(EfiBootServicesData, *Size, Data);
  if (EFI_ERROR(Status)) { File->Close(File); return Status; }
  ReadSize = *Size;
  Status = File->Read(File, &ReadSize, *Data);
  File->Close(File);
  if (EFI_ERROR(Status) || ReadSize != *Size) {
    gBS->FreePool(*Data); *Data = NULL;
    return EFI_ERROR(Status) ? Status : EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

static VOID DrawRgb(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, CONST UINT8 *Rgb,
                    UINT32 Width, UINT32 Height, UINT32 X, UINT32 Y) {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Pixels;
  UINTN Count, I;
  if (Width == 0 || Height == 0 || Width > 4096 || Height > 4096) return;
  Count = (UINTN)Width * Height;
  if (Count > (16U * 1024U * 1024U)) return;
  if (EFI_ERROR(gBS->AllocatePool(EfiBootServicesData,
                                 Count * sizeof(*Pixels), (VOID **)&Pixels))) return;
  for (I = 0; I < Count; ++I) {
    Pixels[I].Red = Rgb[I * 3];
    Pixels[I].Green = Rgb[I * 3 + 1];
    Pixels[I].Blue = Rgb[I * 3 + 2];
    Pixels[I].Reserved = 0;
  }
  Gop->Blt(Gop, Pixels, EfiBltBufferToVideo, 0, 0, X, Y, Width, Height, 0);
  gBS->FreePool(Pixels);
}

static VOID PaintSplash(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, CONST UINT8 *Data,
                        UINTN Size, UINT32 Frame) {
  LIGHTOS_SPLASH_HEADER H;
  UINTN LogoBytes, FrameBytes, Needed;
  UINT32 ScreenW, ScreenH, LogoX, LogoY, AnimX, AnimY;
  UINT8 *Logo;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = { 0, 0, 0, 0 };
  if (Size < sizeof(H)) return;
  H.Magic = ReadLe32(Data);
  H.LogoWidth = ReadLe32(Data + 4); H.LogoHeight = ReadLe32(Data + 8);
  H.AnimWidth = ReadLe32(Data + 12); H.AnimHeight = ReadLe32(Data + 16);
  H.FrameCount = ReadLe32(Data + 20); H.FrameDelayMs = ReadLe32(Data + 24);
  if (H.Magic != SIGNATURE_32('L','S','P','1') || H.FrameCount == 0 ||
      H.FrameCount > SPLASH_MAX_FRAMES || H.FrameDelayMs == 0 ||
      H.LogoWidth == 0 || H.LogoHeight == 0 ||
      H.AnimWidth == 0 || H.AnimHeight == 0) return;
  LogoBytes = (UINTN)H.LogoWidth * H.LogoHeight * 3;
  FrameBytes = (UINTN)H.AnimWidth * H.AnimHeight * 3;
  Needed = sizeof(H) + LogoBytes + FrameBytes * H.FrameCount;
  if (Needed != Size || LogoBytes > Size || FrameBytes > Size) return;
  ScreenW = Gop->Mode->Info->HorizontalResolution;
  ScreenH = Gop->Mode->Info->VerticalResolution;
  Gop->Blt(Gop, &Black, EfiBltVideoFill, 0, 0, 0, 0, ScreenW, ScreenH, 0);
  LogoX = H.LogoWidth < ScreenW ? (ScreenW - H.LogoWidth) / 2 : 0;
  LogoY = H.LogoHeight < ScreenH ? (ScreenH - H.LogoHeight) / 2 : 0;
  Logo = (UINT8 *)Data + sizeof(H);
  DrawRgb(Gop, Logo, H.LogoWidth, H.LogoHeight, LogoX, LogoY);
  if (Frame >= H.FrameCount) Frame = H.FrameCount - 1;
  AnimX = H.AnimWidth < ScreenW ? (ScreenW - H.AnimWidth) / 2 : 0;
  AnimY = H.AnimHeight + 16 < ScreenH ? ScreenH - H.AnimHeight - 16 : 0;
  DrawRgb(Gop, Logo + LogoBytes + (UINTN)Frame * FrameBytes,
          H.AnimWidth, H.AnimHeight, AnimX, AnimY);
}

static VOID ShowSplash(EFI_FILE_PROTOCOL *Root) {
  EFI_STATUS Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  VOID *Data = NULL;
  UINTN Size = 0, I, Pass, FrameCount, Delay;
  Status = gBS->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  if (EFI_ERROR(Status) || Gop == NULL) {
    Print(L"LightOS UEFI: GOP graphics unavailable (%r).\r\n", Status);
    gBS->Stall(1500000);
    return;
  }
  Status = ReadFile(Root, L"\\EFI\\LightOS\\splash.bin", &Data, &Size);
  if (EFI_ERROR(Status) || Data == NULL) {
    Print(L"LightOS UEFI: splash.bin missing/unreadable (%r).\r\n", Status);
    gBS->Stall(1500000);
    return;
  }
  if (Size >= sizeof(LIGHTOS_SPLASH_HEADER)) {
    FrameCount = ReadLe32((UINT8 *)Data + 20);
    Delay = ReadLe32((UINT8 *)Data + 24);
    if (FrameCount > 0 && FrameCount <= SPLASH_MAX_FRAMES && Delay >= 10 && Delay <= 2000) {
      /* One pass only: the splash must not outlast the actual boot. */
      for (Pass = 0; Pass < 1; ++Pass) {
        for (I = 0; I < FrameCount; ++I) {
          PaintSplash(Gop, Data, Size, (UINT32)I);
          gBS->Stall(Delay * 1000);
        }
      }
    } else {
      Print(L"LightOS UEFI: splash.bin has an invalid frame header.\r\n");
      gBS->Stall(1500000);
    }
  }
  gBS->FreePool(Data);
}

static VOID WaitForKey(VOID) {
  EFI_INPUT_KEY Key;
  if (gST->ConIn != NULL) {
    gST->ConIn->Reset(gST->ConIn, FALSE);
    gST->ConIn->ReadKeyStroke(gST->ConIn, &Key);
  }
}

EFI_STATUS EFIAPI UefiMain(IN EFI_HANDLE ImageHandle,
                           IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage = NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem = NULL;
  EFI_FILE_PROTOCOL *Root = NULL;
  EFI_DEVICE_PATH_PROTOCOL *GrubPath = NULL;
  EFI_HANDLE GrubImage = NULL;
  (VOID)SystemTable;
  Status = gBS->OpenProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid,
      (VOID **)&LoadedImage, ImageHandle, NULL, EFI_OPEN_PROTOCOL_GET_PROTOCOL);
  if (EFI_ERROR(Status) || LoadedImage == NULL || LoadedImage->DeviceHandle == NULL) {
    Print(L"LightOS UEFI: cannot identify the boot volume (%r).\r\n", Status);
    WaitForKey(); return EFI_ERROR(Status) ? Status : EFI_NOT_FOUND;
  }
  Status = gBS->OpenProtocol(LoadedImage->DeviceHandle,
      &gEfiSimpleFileSystemProtocolGuid, (VOID **)&FileSystem,
      ImageHandle, NULL, EFI_OPEN_PROTOCOL_GET_PROTOCOL);
  if (!EFI_ERROR(Status)) FileSystem->OpenVolume(FileSystem, &Root);
  GrubPath = FileDevicePath(LoadedImage->DeviceHandle, L"\\EFI\\LightOS\\grubx64.efi");
  if (GrubPath == NULL) {
    if (Root != NULL) {
      Root->Close(Root);
    }
    return EFI_OUT_OF_RESOURCES;
  }
  Status = gBS->LoadImage(FALSE, ImageHandle, GrubPath, NULL, 0, &GrubImage);
  FreePool(GrubPath);
  if (EFI_ERROR(Status)) {
    Print(L"LightOS UEFI: GRUB EFI loader not found (%r).\r\n", Status);
    if (Root != NULL) {
      Root->Close(Root);
    }
    WaitForKey();
    return Status;
  }
  if (Root != NULL) { ShowSplash(Root); Root->Close(Root); }
  Print(L"LightOS UEFI: starting GRUB.\r\n");
  Status = gBS->StartImage(GrubImage, NULL, NULL);
  Print(L"LightOS boot loader returned (%r).\r\n", Status);
  WaitForKey(); return Status;
}
