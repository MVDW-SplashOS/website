#include "ffi.h"
#include <stdlib.h>
#include <string.h>

#define T(name, size, id) ffi_type ffi_type_##name = { size, size, id, NULL }
ffi_type ffi_type_void = { 1, 1, FFI_TYPE_VOID, NULL };
T (uint8, 1, FFI_TYPE_UINT8);   T (sint8, 1, FFI_TYPE_SINT8);
T (uint16, 2, FFI_TYPE_UINT16); T (sint16, 2, FFI_TYPE_SINT16);
T (uint32, 4, FFI_TYPE_UINT32); T (sint32, 4, FFI_TYPE_SINT32);
T (uint64, 8, FFI_TYPE_UINT64); T (sint64, 8, FFI_TYPE_SINT64);
T (float, 4, FFI_TYPE_FLOAT);   T (double, 8, FFI_TYPE_DOUBLE);
T (pointer, 4, FFI_TYPE_POINTER);

#define MAX_ARGS 16
typedef uint64_t (*Fn) (uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

ffi_status
ffi_prep_cif (ffi_cif *cif, ffi_abi abi, unsigned nargs, ffi_type *rtype, ffi_type **atypes)
{
  if (nargs > MAX_ARGS)
    return FFI_BAD_TYPEDEF;
  cif->abi = abi;
  cif->nargs = nargs;
  cif->rtype = rtype;
  cif->arg_types = atypes;
  return FFI_OK;
}

static uint64_t
load (const ffi_type *type, const void *p)
{
  switch (type->type)
    {
    case FFI_TYPE_UINT8: return *(const uint8_t *) p;
    case FFI_TYPE_SINT8: return (uint32_t) (int32_t) *(const int8_t *) p;
    case FFI_TYPE_UINT16: return *(const uint16_t *) p;
    case FFI_TYPE_SINT16: return (uint32_t) (int32_t) *(const int16_t *) p;
    case FFI_TYPE_UINT64: case FFI_TYPE_SINT64: case FFI_TYPE_DOUBLE:
      return *(const uint64_t *) p;
    case FFI_TYPE_STRUCT: return (uintptr_t) p;
    default: return *(const uint32_t *) p;
    }
}

void
ffi_call (ffi_cif *cif, void (*fn) (void), void *rvalue, void **avalue)
{
  uint64_t a[MAX_ARGS] = { 0 }, r;

  for (unsigned i = 0; i < cif->nargs; i++)
    a[i] = load (cif->arg_types[i], avalue[i]);
  r = ((Fn) (void *) fn) (a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8],
                          a[9], a[10], a[11], a[12], a[13], a[14], a[15]);
  if (rvalue == NULL)
    return;
  /* like libffi: small integers are widened to a full ffi_arg */
  switch (cif->rtype->type)
    {
    case FFI_TYPE_VOID: break;
    case FFI_TYPE_UINT8: *(ffi_arg *) rvalue = (uint8_t) r; break;
    case FFI_TYPE_SINT8: *(ffi_sarg *) rvalue = (int8_t) r; break;
    case FFI_TYPE_UINT16: *(ffi_arg *) rvalue = (uint16_t) r; break;
    case FFI_TYPE_SINT16: *(ffi_sarg *) rvalue = (int16_t) r; break;
    case FFI_TYPE_UINT64: case FFI_TYPE_SINT64: case FFI_TYPE_DOUBLE:
      memcpy (rvalue, &r, 8); break;
    default: { uint32_t v = (uint32_t) r; memcpy (rvalue, &v, 4); }
    }
}
