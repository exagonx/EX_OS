use std::collections::HashMap;

/// a doc comment
#[derive(Debug, Clone)]
pub struct Punto {
    pub x: i32,
    y: i32,
    nome: &'static str,
}

enum Forma { Cerchio(f64), Quadrato { lato: f64 }, Vuota }

const MASSIMO: usize = 100;
static mut CONTA: u32 = 0;

impl Punto {
    pub fn nuovo(x: i32, y: i32) -> Self { Punto { x, y, nome: "p" } }
    fn somma(&self, altro: &Punto) -> i32 { self.x + altro.x }
}

trait Disegna { fn disegna(&self, scala: f32); }

fn main() {
    let mut mappa: HashMap<String, i32> = HashMap::new();
    let p = Punto::nuovo(1, 2);
    let s = r#"grezza "con" virgolette"#;
    /* nested /* comment */ still */
    println!("{}", p.somma(&p));
}
macro_rules! quadrato { ($x:expr) => { $x * $x }; }
type Mappa = HashMap<String, i32>;
