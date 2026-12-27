// the compiler emits this helper for arrays of objects without destructors. the
// linker folds identical copies into one function

// a stand-in for any element's class. a pointer to its member function is just
// the function's address, which is how the compiler passes a constructor
struct Element {
};
typedef void (Element::*MemberConstructor)();

void __stdcall vector_constructor_iterator(Element *element, unsigned int size,
                                           int count,
                                           MemberConstructor constructor)
{
    while (--count >= 0) {
        (element->*constructor)();
        element = (Element *)((char *)element + size);
    }
}

// @hack link: a datum that only holds the function's address, so that the one
// copy the linker keeps is named vector_constructor_iterator
void *vector_constructor_iterator_taker = (void *)vector_constructor_iterator;
