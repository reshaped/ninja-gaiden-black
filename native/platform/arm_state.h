#pragma once

// A queued word holds whatever the Xbox passed on the stack: an integer, a
// pointer, a float's bits, or nothing the callee reads. Hand those bits over in
// the type of the recovered prototype when the renderer consumes the command. A
// cast would turn a float's bits into the number they spell. Only a pointer may
// be wider than the Xbox's word.
template <class A> inline A state_argument(StateWord word)
{
    static_assert(__is_pointer(A) || sizeof(A) <= sizeof(int),
                  "the Xbox passed this callback more than one word");
    A argument;
    __builtin_memcpy(&argument, &word, sizeof(argument));
    return argument;
}

template <class R> inline void state_invoke(R (*function)(), StateWord, void *)
{
    function();
}

template <class R, class A>
inline void state_invoke(R (*function)(A), StateWord argument, void *)
{
    function(state_argument<A>(argument));
}

template <class R, class A, class B>
inline void state_invoke(R (*function)(A, B), StateWord argument,
                         void *material)
{
    function(state_argument<A>(argument), static_cast<B>(material));
}

template <auto Function> void state_callback(StateWord argument)
{
    state_invoke(Function, argument, nullptr);
}

template <auto Function>
void state_material_callback(StateWord argument, void *material)
{
    state_invoke(Function, argument, material);
}
