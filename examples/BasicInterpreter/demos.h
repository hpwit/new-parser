// The programs of LOAD n: their first line is the title LOAD prints.
#pragma once

static const char *const demos[] = {

// 1
R"BAS(10 REM TIMES TABLE
20 FOR I = 1 TO 10
30 FOR J = 1 TO 10
40 PRINT TAB((J - 1) * 5); I * J;
50 NEXT J
60 PRINT
70 NEXT I
)BAS",

// 2
R"BAS(10 REM PRIME NUMBERS (A SIEVE)
20 N = 1000
30 DIM F(1000)
40 FOR I = 2 TO N
50 IF F(I) = 1 THEN 90
60 C = C + 1
70 IF I < 100 THEN PRINT I;
80 FOR J = I + I TO N STEP I : F(J) = 1 : NEXT J
90 NEXT I
100 PRINT : PRINT C; "primes up to"; N
)BAS",

// 3
R"BAS(10 REM MANDELBROT SET
20 C$ = " .:-=+*#%@"
30 FOR Y = -1.2 TO 1.2 STEP 0.1
40 FOR X = -2.1 TO 0.8 STEP 0.045
50 A = 0 : B = 0 : I = 0
60 WHILE I < 27 AND A * A + B * B < 4
70 T = A * A - B * B + X : B = 2 * A * B + Y : A = T : I = I + 1
80 WEND
90 PRINT MID$(C$, INT(I / 3) + 1, 1);
100 NEXT X
110 PRINT
120 NEXT Y
)BAS",

// 4
R"BAS(10 REM EIGHT QUEENS
20 N = 8 : DIM Q(8)
30 R = 1 : Q(1) = 0
40 IF R = 0 THEN 200
50 Q(R) = Q(R) + 1
60 IF Q(R) > N THEN R = R - 1 : GOTO 40
70 OK = 1
80 FOR I = 1 TO R - 1
90 IF Q(I) = Q(R) OR ABS(Q(I) - Q(R)) = R - I THEN OK = 0 : I = R
100 NEXT I
110 IF OK = 0 THEN 50
120 IF R < N THEN R = R + 1 : Q(R) = 0 : GOTO 40
130 S = S + 1
140 IF S > 1 THEN 50
150 FOR I = 1 TO N
160 FOR J = 1 TO N
170 IF Q(I) = J THEN PRINT "Q "; ELSE PRINT ". ";
180 NEXT J : PRINT : NEXT I
190 GOTO 50
200 PRINT S; "solutions"
)BAS",

// 5
R"BAS(10 REM GUESS THE NUMBER
20 RANDOMIZE TIMER * 1000
30 N = INT(RND(1) * 100) + 1 : T = 0
40 PRINT "I have a number from 1 to 100."
50 INPUT "Your guess"; G
60 T = T + 1
70 IF G < N THEN PRINT "Too low." : GOTO 50
80 IF G > N THEN PRINT "Too high." : GOTO 50
90 PRINT "Found in"; T; "tries!"
100 INPUT "Again (Y/N)"; A$
110 IF LEFT$(A$, 1) = "Y" OR LEFT$(A$, 1) = "y" THEN 30
)BAS",

// 6
R"BAS(10 REM STRINGS
20 READ N
30 FOR I = 1 TO N
40 READ W$, V
50 R$ = ""
60 FOR J = LEN(W$) TO 1 STEP -1 : R$ = R$ + MID$(W$, J, 1) : NEXT J
70 PRINT W$; TAB(12); R$; TAB(24); V; TAB(32);
80 IF W$ = R$ THEN PRINT "palindrome" ELSE PRINT "no"
90 NEXT I
100 DATA 4, "LEVEL", 1.5, BASIC, 2.25, "ROTATOR", 100, "HELLO, YOU", -3
)BAS",

// 7
R"BAS(10 REM SINE WAVES
20 FOR A = 0 TO 12.6 STEP 0.35
30 S = INT(30 + 24 * SIN(A)) : C = INT(30 + 24 * COS(A))
40 IF S < C THEN PRINT TAB(S); "*"; TAB(C); "o"
50 IF S > C THEN PRINT TAB(C); "o"; TAB(S); "*"
60 IF S = C THEN PRINT TAB(S); "#"
70 NEXT A
)BAS",

// 8
R"BAS(10 REM BENCHMARK
20 T = TIMER
30 FOR I = 1 TO 100000 : NEXT I
40 PRINT "100000 empty loops"; TAB(28); TIMER - T; "s"
50 T = TIMER : S = 0
60 FOR I = 1 TO 50000 : S = S + I * 2 - I / 4 : NEXT I
70 PRINT "50000 sums"; TAB(28); TIMER - T; "s"
80 T = TIMER : DIM F(2000)
90 FOR K = 1 TO 3 : C = 0
100 FOR I = 2 TO 2000 : F(I) = 0 : NEXT I
110 FOR I = 2 TO 2000
120 IF F(I) = 0 THEN C = C + 1 : FOR J = I + I TO 2000 STEP I : F(J) = 1 : NEXT J
130 NEXT I : NEXT K
140 PRINT "3 sieves of 2000"; TAB(28); TIMER - T; "s"; C; "primes"
150 T = TIMER : K = 0
160 GOSUB 200 : K = K + 1 : IF K < 20000 THEN 160
170 PRINT "20000 GOSUB"; TAB(28); TIMER - T; "s"
180 END
200 RETURN
)BAS"};

static const int demoCount = sizeof(demos) / sizeof(demos[0]);
