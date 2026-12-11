// Translate every .dxso in a folder to MSL with mtld3d's own emitter.
use mtld3d_core::dxso::{self, Declaration, ShaderType, TextureType, VariantKey, VsSamplerKinds};
use std::{env, fs};
fn main() {
    let a: Vec<String> = env::args().collect();
    let (mut ok, mut bad) = (0, 0);
    let mut files: Vec<_> = fs::read_dir(&a[1]).unwrap().map(|e| e.unwrap().path()).filter(|p| p.extension().is_some_and(|x| x == "dxso")).collect();
    files.sort();
    for p in files {
        let stem = p.file_stem().unwrap().to_str().unwrap().to_owned();
        let w: Vec<u32> = fs::read(&p).unwrap().chunks_exact(4).map(|c| u32::from_le_bytes(c.try_into().unwrap())).collect();
        let prog = match dxso::parse(&w) { Ok(x) => x, Err(e) => { println!("PARSE {stem} {e:?}"); bad += 1; continue } };
        let (mut cube, mut vol, mut flat) = (0u16, 0u16, 0u16);
        for d in &prog.declarations {
            if let Declaration::Sampler { texture_type, reg } = d {
                let b = 1u16 << reg.index;
                match texture_type { TextureType::TextureCube => cube |= b, TextureType::Texture3D => vol |= b, _ => flat |= b }
            }
        }
        let mut outs = vec![];
        match prog.shader_type {
            ShaderType::Vertex => outs.push(("", dxso::emit_vs_programmable_with(&prog, u16::MAX, 0, VsSamplerKinds { cube_mask: cube as u8, volume_mask: vol as u8, ..Default::default() }))),
            ShaderType::Pixel => {
                let k = VariantKey { cube_sampler_mask: cube, volume_sampler_mask: vol, ..VariantKey::default() };
                outs.push(("", dxso::emit_ps_programmable(&prog, k)));
                // The shadow paths bind depth textures: also emit with every 2D slot as depth.
                if flat != 0 { outs.push(("_depth", dxso::emit_ps_programmable(&prog, VariantKey { depth_sampler_mask: flat, ..k }))); }
            }
        }
        for (suffix, r) in outs {
            match r {
                Ok(s) => { fs::write(format!("{}/{stem}{suffix}.metal", a[2]), s).unwrap(); ok += 1 }
                Err(e) => { println!("EMIT {stem}{suffix} {e:?}"); bad += 1 }
            }
        }
    }
    println!("{ok} emitted, {bad} failed");
}
