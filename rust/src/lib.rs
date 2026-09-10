#![cfg_attr(target_os = "none", no_std)]
#![allow(non_snake_case)]

use base64::{engine::general_purpose::STANDARD, DecodeSliceError, Engine};
use core::slice;
#[cfg(target_os = "none")]
use core::panic::PanicInfo;

#[cfg(target_os = "none")]
#[panic_handler]
fn Panic(_info: &PanicInfo) -> ! {
    loop {
        core::hint::spin_loop();
    }
}

/// Encodes bytes with the standard alphabet and padding, without a terminator.
/// Returns bytes written, -1 for invalid arguments, or -2 for insufficient space.
///
/// # Safety
/// Pointers must be non-null (even for zero lengths), valid for their supplied
/// lengths, and input/output regions must not overlap. Output must be writable.
#[no_mangle]
pub unsafe extern "C" fn RustBase64Encode(input: *const u8, inputLength: usize, output: *mut u8, outputCapacity: usize) -> isize {
    let inputNull = input.is_null();
    let outputNull = output.is_null();
    if inputNull || outputNull || inputLength > isize::MAX as usize || outputCapacity > isize::MAX as usize {
        return -1;
    }
    let source = slice::from_raw_parts(input, inputLength);
    let destination = slice::from_raw_parts_mut(output, outputCapacity);
    let result = STANDARD.encode_slice(source, destination);
    match result {
        Ok(length) => length as isize,
        Err(_) => -2,
    }
}

/// Decodes standard padded base64. Returns bytes written, -1 for invalid
/// arguments, -2 for insufficient space, or -3 for malformed base64.
/// Output may be partially modified on failure; discard it in that case.
///
/// # Safety
/// Pointers must be non-null (even for zero lengths), valid for their supplied
/// lengths, and input/output regions must not overlap. Output must be writable.
#[no_mangle]
pub unsafe extern "C" fn RustBase64Decode(input: *const u8, inputLength: usize, output: *mut u8, outputCapacity: usize) -> isize {
    let inputNull = input.is_null();
    let outputNull = output.is_null();
    if inputNull || outputNull || inputLength > isize::MAX as usize || outputCapacity > isize::MAX as usize {
        return -1;
    }
    let source = slice::from_raw_parts(input, inputLength);
    let destination = slice::from_raw_parts_mut(output, outputCapacity);
    let result = STANDARD.decode_slice(source, destination);
    match result {
        Ok(length) => length as isize,
        Err(DecodeSliceError::OutputSliceTooSmall) => -2,
        Err(DecodeSliceError::DecodeError(_)) => -3,
    }
}
