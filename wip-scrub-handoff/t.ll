target triple = "arm64-apple-macosx15.0.0"
declare ptr @llvm.stacksave.p0()
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)
declare void @ext(ptr)
define internal fastcc i64 @body(ptr %a, i64 %k, ptr %low) noinline noredzone nounwind "frame-pointer"="non-leaf" {
entry:
  %sp = call ptr @llvm.stacksave.p0()
  store ptr %sp, ptr %low
  %buf = alloca [64 x i64], align 8
  call void @ext(ptr %buf)
  %v = load i64, ptr %buf
  %r = add i64 %v, %k
  ret i64 %r
}
define i64 @outer(ptr %a, i64 %k) noinline noredzone nounwind "zero-call-used-regs"="all" "frame-pointer"="non-leaf" {
entry:
  %low = alloca ptr, align 8
  %r = call fastcc i64 @body(ptr %a, i64 %k, ptr %low)
  %lo = load ptr, ptr %low
  %hi = call ptr @llvm.stacksave.p0()
  %loi = ptrtoint ptr %lo to i64
  %hii = ptrtoint ptr %hi to i64
  %n = sub i64 %hii, %loi
  call void @llvm.memset.p0.i64(ptr %lo, i8 0, i64 %n, i1 true)
  ret i64 %r
}
