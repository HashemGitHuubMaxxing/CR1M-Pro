use std::env;
use std::path::Path;

fn main() {
    println!("cargo:rerun-if-env-changed=CR1M_CORE_LIB_DIR");
    println!("cargo:rerun-if-env-changed=CR1M_RES_OBJ");
    println!("cargo:rerun-if-env-changed=CR1M_MINGW_LIB_DIR");
    println!("cargo:rerun-if-env-changed=CR1M_TOOLCHAIN");
    println!("cargo:rerun-if-env-changed=CR1M_API_HOST");
    println!("cargo:rerun-if-env-changed=CR1M_BUILD_CHANNEL");

    if env::var_os("CARGO_FEATURE_ENGINE_FFI").is_none() {
        return;
    }

    let target_env = env::var("CARGO_CFG_TARGET_ENV").unwrap_or_default();
    let lib_dir = env::var("CR1M_CORE_LIB_DIR").expect(
        "CR1M_CORE_LIB_DIR must point to the directory containing compiled cr1m_core static library",
    );
    let res_obj = env::var("CR1M_RES_OBJ")
        .expect("CR1M_RES_OBJ must point to the compiled Windows resource object (.o or .res)");

    let lib_file = if target_env == "msvc" {
        Path::new(&lib_dir).join("cr1m_core.lib")
    } else {
        Path::new(&lib_dir).join("libcr1m_core.a")
    };
    println!("cargo:rerun-if-changed={}", lib_file.display());
    println!("cargo:rerun-if-changed={}", res_obj);

    println!("cargo:rustc-link-search=native={}", lib_dir);
    println!("cargo:rustc-link-lib=static=cr1m_core");
    println!("cargo:rustc-link-arg-bin=cr1m_pro={}", res_obj);

    // Core C++20 engine Windows system dependencies
    for sys_lib in [
        "bcrypt", "crypt32", "dxgi", "iphlpapi", "winhttp", "winmm", "shell32", "ole32", "psapi",
        "advapi32", "user32", "uuid",
    ] {
        println!("cargo:rustc-link-lib=dylib={}", sys_lib);
    }

    if target_env != "msvc" {
        if let Ok(mingw_lib) = env::var("CR1M_MINGW_LIB_DIR") {
            println!("cargo:rustc-link-search=native={}", mingw_lib);
        }
        // llvm-mingw static C++ runtime (zero external DLL dependencies)
        println!("cargo:rustc-link-lib=static:-bundle=c++");
        println!("cargo:rustc-link-lib=static:-bundle=c++abi");
        println!("cargo:rustc-link-lib=static:-bundle=unwind");
        println!("cargo:rustc-link-lib=static:-bundle=winpthread");
    }
}
