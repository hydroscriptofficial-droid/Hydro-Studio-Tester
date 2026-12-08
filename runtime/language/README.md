# Hydro Language Runtime v0.2.0

Hydro is an independent programming language runtime.

## Run

    hydro
    hydro file.hydro
    hydro -e 'print(2 ^ 10)'

## Variables

    let name = "Hydro"
    var score = 100
    const piValue = 3.14

## Functions

    fn square(x) {
        return x * x
    }

    print(square(5))

## Input and output

    let name = ask("Your name: ")
    print("Hello", name)

## Type conversion and inspection

    print(type(42))
    print(int("25"))
    print(float("2.5"))
    print(str(100))
    print(bool(1))

## Logic

    if true and not false {
        print("Logic works")
    }

    if false or true {
        print("OR works")
    }

## Assertions

    assert(1 == 1)
    assert(true, "Condition failed")

## Math

    print(sqrt(81))
    print(2 ^ 10)
    print(factorial(5))
    print(gcd(24, 18))

## Existing features

- Variables, constants, assignment and deletion
- Functions and return
- If / else if / else
- While loops
- Arithmetic and comparison operators
- Mathematical builtins
- REPL commands

Hydro v0.2.0 is an incremental runtime milestone.
Collections, iteration, classes and module imports are not yet
claimed as implemented in this version.
