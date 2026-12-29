#include <ntddk.h>

#ifndef MmGetSystemAddressForMdlSafe
  #define MmGetSystemAddressForMdlSafe(x, y) MmGetSystemAddressForMdl(x)
#endif
#ifndef MmWriteCombined
  #define MmWriteCombined TRUE
#endif
#ifndef MmCached
  #define MmCached TRUE
#endif

#ifdef NDEBUG
  #define printf(x)
#else
  #define printf(x) DbgPrint x
#endif

#define DEVICE_NAME  L"\\Device\\DirectVGA"
#define SYMLINK_NAME L"\\DosDevices\\DirectVGA"

// 2m is enough for 800x600x32
#define MAP_MEM_LEN  0x200000

typedef struct {
  PMDL MappingMdl;
  PVOID UserAddress;
} DVGA_FILE_EXTENSION, *PDVGA_FILE_EXTENSION;

NTSTATUS Stub(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
  PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
  printf(("Stub: %u\n", stack->MajorFunction));
  Irp->IoStatus.Status = STATUS_SUCCESS;
  Irp->IoStatus.Information = 0;
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

NTSTATUS Create(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
  PFILE_OBJECT fileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
  PDVGA_FILE_EXTENSION fileExtension = (PDVGA_FILE_EXTENSION) ExAllocatePool(NonPagedPool, sizeof(DVGA_FILE_EXTENSION));

  if (fileExtension == NULL) {
    printf(("Unable to allocate file extension\n"));
    Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  fileExtension->MappingMdl = NULL;
  fileExtension->UserAddress = NULL;
  fileObject->FsContext = fileExtension;
  printf(("Created\n"));

  Irp->IoStatus.Status = STATUS_SUCCESS;
  Irp->IoStatus.Information = 0;
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

NTSTATUS Cleanup(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
  PFILE_OBJECT fileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
  PDVGA_FILE_EXTENSION fileExtension = (PDVGA_FILE_EXTENSION) fileObject->FsContext;

  if (fileExtension->MappingMdl != NULL) {
    MmUnmapLockedPages(fileExtension->UserAddress, fileExtension->MappingMdl);
    IoFreeMdl(fileExtension->MappingMdl);
    printf(("User Address unmapped\n"));
  }
  ExFreePool(fileExtension);
  fileExtension = NULL;
  printf(("Cleaned up\n"));

  Irp->IoStatus.Status = STATUS_SUCCESS;
  Irp->IoStatus.Information = 0;
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

NTSTATUS DirectWrite(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
  PUCHAR mappedAddr = *((PVOID *) DeviceObject->DeviceExtension);
  PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
  ULONG size = stack->Parameters.Write.Length;
  PUCHAR buffer = NULL;

  if (Irp->MdlAddress != NULL) {
    buffer = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
  }
  if (buffer == NULL) {
    printf(("Unable to get address for MDL\n"));
    Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INSUFFICIENT_RESOURCES;
  }
  if (size > MAP_MEM_LEN) {
    printf(("Warning: Write size %u exceeds MAP_MEM_LEN (0x%X). Truncating.\n", size, MAP_MEM_LEN));
    size = MAP_MEM_LEN;
  }

  printf(("Ready to write %u bytes from 0x%p to 0x%p\n", size, buffer, mappedAddr));
  __try {
    RtlCopyMemory(mappedAddr, buffer, size);
    printf(("RtlCopyMemory Done\n"));
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = size;
  } __except (
    DbgPrint("Exception Addr: 0x%p\n", ((PEXCEPTION_POINTERS) GetExceptionInformation())->ExceptionRecord->ExceptionAddress),
    EXCEPTION_EXECUTE_HANDLER
  ) {
    printf(("RtlCopyMemory Exception. Current IRQL: %u, Exception Code: 0x%08X\n", KeGetCurrentIrql(), GetExceptionCode()));
    Irp->IoStatus.Status = GetExceptionCode();
    Irp->IoStatus.Information = 0;
  }

  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return Irp->IoStatus.Status;
}

NTSTATUS GetUserAddress(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
  PUCHAR mappedAddr = *((PVOID *) DeviceObject->DeviceExtension);
  PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
  PVOID *buffer = NULL;
  PDVGA_FILE_EXTENSION fileExtension;
  PMDL mdl;
  PVOID userAddress;

  if (stack->Parameters.Read.Length < sizeof(PVOID)) {
    Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_BUFFER_TOO_SMALL;
  }
  if (Irp->MdlAddress != NULL) {
    buffer = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
  }
  if (buffer == NULL) {
    printf(("Unable to get address for MDL\n"));
    Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  fileExtension = (PDVGA_FILE_EXTENSION) stack->FileObject->FsContext;
  if (fileExtension->UserAddress != NULL) {
    printf(("User Address already mapped\n"));
    *buffer = fileExtension->UserAddress;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(PVOID);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
  }

  mdl = IoAllocateMdl(mappedAddr, MAP_MEM_LEN, FALSE, FALSE, NULL);
  if (mdl == NULL) {
    printf(("Failed to allocate MDL\n"));
    Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INSUFFICIENT_RESOURCES;
  }
  __try {
    MmBuildMdlForNonPagedPool(mdl);
    userAddress = MmMapLockedPages(mdl, UserMode);
  } __except (
    DbgPrint("Exception Addr: 0x%p\n", ((PEXCEPTION_POINTERS) GetExceptionInformation())->ExceptionRecord->ExceptionAddress),
    EXCEPTION_EXECUTE_HANDLER
  ) {
    printf(("MmMapLockedPages Exception. Current IRQL: %u, Exception Code: 0x%08X\n", KeGetCurrentIrql(), GetExceptionCode()));
  }
  if (userAddress == NULL) {
    printf(("MmMapLockedPages Failed\n"));
    IoFreeMdl(mdl);
    Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  fileExtension->MappingMdl = mdl;
  fileExtension->UserAddress = userAddress;
  *buffer = userAddress;
  printf(("User Address mapped\n"));

  Irp->IoStatus.Status = STATUS_SUCCESS;
  Irp->IoStatus.Information = sizeof(PVOID);
  IoCompleteRequest(Irp, IO_NO_INCREMENT);
  return STATUS_SUCCESS;
}

void DriverUnload(PDRIVER_OBJECT DriverObject) {
  UNICODE_STRING symlinkName;
  PDEVICE_OBJECT deviceObject = DriverObject->DeviceObject;
  PVOID *mappedAddr = (PVOID *) deviceObject->DeviceExtension;

  if (*mappedAddr != NULL) {
    MmUnmapIoSpace(*mappedAddr, MAP_MEM_LEN);
    *mappedAddr = NULL;
  }

  RtlInitUnicodeString(&symlinkName, SYMLINK_NAME);
  IoDeleteSymbolicLink(&symlinkName);
  IoDeleteDevice(deviceObject);
  printf(("Driver Unloaded\n"));
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath) {
  ULONG i, bus, slot, maxFunc, func, bytesRead, bar0;
  PCI_COMMON_CONFIG pciConfig;
  UNICODE_STRING deviceName, symlinkName;
  PDEVICE_OBJECT deviceObject;
  PVOID *mappedAddr;
  PHYSICAL_ADDRESS physAddr;
  NTSTATUS status;

  RtlInitUnicodeString(&deviceName, DEVICE_NAME);
  RtlInitUnicodeString(&symlinkName, SYMLINK_NAME);
  printf(("DriverEntry\n"));
  status = IoCreateDevice(DriverObject, sizeof(PVOID), &deviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &deviceObject);
  if (!NT_SUCCESS(status)) {
    printf(("Failed to create device object, status = %x\n", status));
    return status;
  }
  deviceObject->Flags |= DO_DIRECT_IO;

  status = IoCreateSymbolicLink(&symlinkName, &deviceName);
  if (!NT_SUCCESS(status)) {
    printf(("Failed to create symbolic link, status = %x\n", status));
    IoDeleteDevice(deviceObject);
    return status;
  }

  // ReactOS/QEMU: 0xFE000000, ReactOS/v86,ReactOS/VBox,WinXP/VBox: 0xE0000000, most modern hardwares: 0xD0000000
  physAddr.QuadPart = 0xE0000000;
  for (bus = 0; bus < 256; bus ++) {
    for (slot = 0; slot < 32; slot ++) {
      bytesRead = HalGetBusData(PCIConfiguration, bus, slot, &pciConfig, sizeof(pciConfig));
      if (bytesRead == 0 || pciConfig.VendorID == 0xFFFF) {
        continue;
      }
      maxFunc = (pciConfig.HeaderType & 0x80) ? 8 : 1;
      for (func = 0; func < maxFunc; func ++) {
        if (func > 0) {
          bytesRead = HalGetBusData(PCIConfiguration, bus, slot | (func << 5), &pciConfig, sizeof(pciConfig));
          if (bytesRead == 0 || pciConfig.VendorID == 0xFFFF) {
            continue;
          }
        }
        if (pciConfig.BaseClass != 0x03 || (pciConfig.HeaderType & 0x7F)) {
          continue;
        }
        bar0 = pciConfig.u.type0.BaseAddresses[0];
        printf(("bus: %u, slot: %u, func: %u, vendorID: 0x%04X, bar0: 0x%08X\n", bus, slot, func, pciConfig.VendorID, bar0));
        // skip windowed framebuffer (usually 0xA0000~0xBFFFF)
        if (bar0 >= 0x80000000 && !(bar0 & 1)) {
          physAddr.QuadPart = bar0 & ~0xF;
          goto exitLoop;
        }
      }
    }
  }
exitLoop:
  mappedAddr = (PVOID *) deviceObject->DeviceExtension;
  *mappedAddr = NULL;
  __try {
    *mappedAddr = MmMapIoSpace(physAddr, MAP_MEM_LEN, MmWriteCombined);
    if (*mappedAddr == NULL) {
      printf(("MmMapIoSpace Failed with MmWriteCombined\n"));
      // MmCached looks okay on v86, QEMU and VBox
      *mappedAddr = MmMapIoSpace(physAddr, MAP_MEM_LEN, MmCached);
      // Fallback to MmNonCached?
    }
    printf(("MmMapIoSpace Done\n"));
  } __except (
    DbgPrint("Exception Addr: 0x%p\n", ((PEXCEPTION_POINTERS) GetExceptionInformation())->ExceptionRecord->ExceptionAddress),
    EXCEPTION_EXECUTE_HANDLER
  ) {
    printf(("MmMapIoSpace Exception. Current IRQL: %u, Exception Code: 0x%08X\n", KeGetCurrentIrql(), GetExceptionCode()));
  }
  if (*mappedAddr == NULL) {
    printf(("MmMapIoSpace Failed\n"));
    IoDeleteSymbolicLink(&symlinkName);
    IoDeleteDevice(deviceObject);
    return STATUS_INSUFFICIENT_RESOURCES;
  }

  for (i = 0; i < IRP_MJ_MAXIMUM_FUNCTION; i++) {
    DriverObject->MajorFunction[i] = Stub;
  }
  DriverObject->MajorFunction[IRP_MJ_CREATE] = Create;
  DriverObject->MajorFunction[IRP_MJ_READ] = GetUserAddress;
  DriverObject->MajorFunction[IRP_MJ_WRITE] = DirectWrite;
  DriverObject->MajorFunction[IRP_MJ_CLEANUP] = Cleanup;
  DriverObject->DriverUnload = DriverUnload;
  deviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

  return STATUS_SUCCESS;
}
