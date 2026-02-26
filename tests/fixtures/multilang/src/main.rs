use std::io;
mod config;

struct AppState {
    name: String,
    running: bool,
}

enum Command {
    Start,
    Stop,
    Status,
}

trait Runnable {
    fn run(&self) -> io::Result<()>;
}

impl Runnable for AppState {
    fn run(&self) -> io::Result<()> {
        println!("{}", self.name);
        Ok(())
    }
}

fn main() {
    let state = AppState {
        name: String::from("demo"),
        running: true,
    };
    state.run().unwrap();
}
