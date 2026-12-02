// The programs of n LOAD, interpreted line by line as if they were typed.
#pragma once

static const char *const demos[] = {

// 1
R"FTH(\ numbers: factorials, Fibonacci, gcd
: fact ( n -- n! ) dup 2 < if drop 1 else dup 1- recurse * then ;
: fib ( n -- f ) 0 1 rot 0 ?do tuck + loop drop ;
: gcd ( a b -- d ) begin dup while tuck mod repeat drop ;
: facts 11 1 do i 3 .r ." ! = " i fact . cr loop ;
: fibs 20 0 do i fib . loop cr ;
facts fibs
." gcd of 1071 and 462: " 1071 462 gcd . cr
)FTH",

// 2
R"FTH(\ prime numbers: a sieve of bytes
1000 constant size
create flags size allot
: flag ( n -- addr ) flags + ;
: strike ( n -- ) dup 2* size < if size over 2* do 0 i flag c! dup +loop then drop ;
: sieve flags size 1 fill size 2 do i flag c@ if i strike then loop ;
: primes 0 size 2 do i flag c@ if 1+ i 100 < if i . then then loop ;
sieve primes cr . ." primes up to " size . cr
)FTH",

// 3
R"FTH(\ the Mandelbrot set, in fixed point (4096 is 1)
variable x0  variable y0  variable zx  variable zy
: f* ( a b -- c ) * 12 rshift dup 524288 and if 1048576 - then ;
: sq dup f* ;
: step zx @ sq zy @ sq - x0 @ +  zx @ zy @ f* 2* y0 @ + zy ! zx ! ;
: out? zx @ sq zy @ sq + 16384 > ;
: count ( -- n ) 0 zx ! 0 zy ! 27 27 0 do step out? if drop i leave then loop ;
create shades char . c, char . c, char : c, char - c, char = c, char + c, char * c, char # c, char % c, char @ c,
: shade ( n -- ) 3 / shades + c@ emit ;
: row ( y -- ) y0 ! 64 0 do i 185 * 8600 - x0 ! count shade loop cr ;
: mandel 25 0 do i 400 * 4800 - row loop ;
mandel
)FTH",

// 4
R"FTH(\ eight queens
variable solutions
create board 8 cells allot
: queen ( row -- addr ) cells board + ;
: safe? ( row -- flag ) true swap dup 0 ?do
  dup queen @ i queen @ -  dup 0= if drop swap drop false swap leave then
  abs over i - = if swap drop false swap leave then loop drop ;
: show solutions @ 1 = if 8 0 do 8 0 do j queen @ i = if ." Q " else ." . " then loop cr loop then ;
: place ( row -- ) dup 8 = if drop 1 solutions +! show exit then
  8 0 do i over queen ! dup safe? if dup 1+ recurse then loop drop ;
0 solutions ! 0 place solutions @ . ." solutions" cr
)FTH",

// 5
R"FTH(\ the towers of Hanoi: pegs 1, 2 and 3
variable moves
: move ( from to -- ) 1 moves +! swap . ." -> " . ."   " moves @ 8 mod 0= if cr then ;
: other ( from to -- peg ) + 6 swap - ;
: hanoi ( n from to -- ) 2 pick 0= if 2drop drop exit then
  2 pick 1- 2 pick 2 pick 2dup other nip recurse
  2dup move
  2 pick 1- 2 pick 2 pick 2dup other rot drop swap recurse
  2drop drop ;
0 moves ! 5 1 3 hanoi cr moves @ . ." moves" cr
)FTH",

// 6
R"FTH(\ words that make words: CREATE ... DOES>
: array create cells allot does> swap cells + ;
10 array squares
: fill-squares 10 0 do i i * i squares ! loop ;
: show 10 0 do i squares @ . loop cr ;
fill-squares show
: colour create , does> @ ." colour number " . cr ;
1 colour red 2 colour green 3 colour blue
red green blue
: unless postpone 0= postpone if ; immediate
: odd? ( n -- ) dup 1 and unless . ." is even" else . ." is odd" then cr ;
7 odd? 8 odd?
: size ( n -- ) case 0 of ." none" endof 1 of ." one" endof 2 of ." a pair" endof dup . ." of them" endcase cr ;
0 size 1 size 2 size 5 size
: twice ( xt -- ) dup execute execute ;
: star ." * " ;
' star twice cr
)FTH",

// 7
R"FTH(\ Sierpinski's triangle
: row ( y -- ) 31 over - spaces dup 1+ 0 do dup i - i and if space space else [char] * emit space then loop drop cr ;
: triangle 32 0 do i row loop ;
triangle
)FTH",

// 8
R"FTH(\ benchmark: milliseconds
: ms ( start -- ) ticks swap - . ." ms" cr ;
: empty 100000 0 do loop ;
: sums 0 50000 0 do i 2 * + i 4 / - loop drop ;
: fib dup 2 < if exit then dup 1- recurse swap 2 - recurse + ;
create flags 2000 allot
: strike ( n -- ) dup 1000 < if 2000 over 2* do 0 i flags + c! dup +loop then drop ;
: sieve flags 2000 1 fill 2000 2 do i flags + c@ if i strike then loop ;
." 100000 empty loops: " ticks empty ms
." 50000 sums: " ticks sums ms
." fib of 18: " ticks 18 fib drop ms
." 3 sieves of 2000: " ticks sieve sieve sieve ms
)FTH"};

static const int demoCount = sizeof(demos) / sizeof(demos[0]);
