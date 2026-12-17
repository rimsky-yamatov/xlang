const stdio = @c("stdio.h")
const cmath = @c("math.h")

fn main() {
  stdio::printf("Hello from C interop, sqrt(2)=%f\n", cmath::sqrt(2.0))
}
