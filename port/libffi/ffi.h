/* A libffi for this port only.
 *
 * Everything is linked with EMULATE_FUNCTION_POINTER_CASTS: in the function
 * table every function takes and returns 64-bit integers, whatever its real
 * type. So a call with any signature is a call with sixteen of those. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum { FFI_OK = 0, FFI_BAD_TYPEDEF, FFI_BAD_ABI } ffi_status;
typedef enum { FFI_DEFAULT_ABI = 1 } ffi_abi;
typedef unsigned long ffi_arg;
typedef signed long ffi_sarg;

typedef struct _ffi_type {
  size_t size;
  unsigned short alignment;
  unsigned short type;
  struct _ffi_type **elements;
} ffi_type;

typedef struct {
  ffi_abi abi;
  unsigned nargs;
  ffi_type **arg_types;
  ffi_type *rtype;
} ffi_cif;

enum { FFI_TYPE_VOID, FFI_TYPE_INT, FFI_TYPE_FLOAT, FFI_TYPE_DOUBLE,
       FFI_TYPE_UINT8 = 5, FFI_TYPE_SINT8, FFI_TYPE_UINT16, FFI_TYPE_SINT16,
       FFI_TYPE_UINT32, FFI_TYPE_SINT32, FFI_TYPE_UINT64, FFI_TYPE_SINT64,
       FFI_TYPE_STRUCT, FFI_TYPE_POINTER };

extern ffi_type ffi_type_void, ffi_type_uint8, ffi_type_sint8, ffi_type_uint16,
  ffi_type_sint16, ffi_type_uint32, ffi_type_sint32, ffi_type_uint64,
  ffi_type_sint64, ffi_type_float, ffi_type_double, ffi_type_pointer;
#define ffi_type_uchar ffi_type_uint8
#define ffi_type_schar ffi_type_sint8
#define ffi_type_ushort ffi_type_uint16
#define ffi_type_sshort ffi_type_sint16
#define ffi_type_uint ffi_type_uint32
#define ffi_type_sint ffi_type_sint32
#define ffi_type_ulong ffi_type_uint32
#define ffi_type_slong ffi_type_sint32

#define FFI_FN(f) ((void (*) (void)) f)

ffi_status ffi_prep_cif (ffi_cif *cif, ffi_abi abi, unsigned nargs,
                         ffi_type *rtype, ffi_type **atypes);
void ffi_call (ffi_cif *cif, void (*fn) (void), void *rvalue, void **avalue);
