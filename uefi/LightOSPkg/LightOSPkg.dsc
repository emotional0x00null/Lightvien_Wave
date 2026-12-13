# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
[Defines]
  DSC_SPECIFICATION              = 0x00010005
  PLATFORM_GUID                  = 71ce1de8-a4b4-4b58-aef8-12398a581101
  PLATFORM_VERSION               = 1.0
  PLATFORM_NAME                  = LightOSPkg
  SKUID_IDENTIFIER               = DEFAULT
  SUPPORTED_ARCHITECTURES        = X64
  BUILD_TARGETS                  = DEBUG|RELEASE
  OUTPUT_DIRECTORY               = Build/LightOSPkg

[Packages]
  MdePkg/MdePkg.dec
  LightOSPkg/LightOSPkg.dec

[LibraryClasses]
  UefiApplicationEntryPoint|MdePkg/Library/UefiApplicationEntryPoint/UefiApplicationEntryPoint.inf
  UefiLib|MdePkg/Library/UefiLib/UefiLib.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiRuntimeServicesTableLib|MdePkg/Library/UefiRuntimeServicesTableLib/UefiRuntimeServicesTableLib.inf
  DevicePathLib|MdePkg/Library/UefiDevicePathLib/UefiDevicePathLib.inf
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  PrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf

  # Supply common EDK II library classes used transitively by MdePkg libs,
  # including RegisterFilterLib and StackCheckLib on current EDK II.
!include MdePkg/MdeLibs.dsc.inc

[Components]
  LightOSPkg/LightOSLoader/LightOSLoader.inf
