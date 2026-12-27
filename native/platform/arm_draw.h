#pragma once

// A queue item carries one integer or pointer. Invoke the original prototype,
// including no-argument callbacks, without calling a mismatched function type.
template <class R> inline void draw_invoke(R (*function)(), DrawArgument)
{
    function();
}

template <class R, class A>
inline void draw_invoke(R (*function)(A), DrawArgument value)
{
    function((A)value);
}

template <auto Function> void draw_callback(DrawArgument argument)
{
    draw_invoke(Function, argument);
}
