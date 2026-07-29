#include "indirect_test.hh"

#include <cassert>
#include <compare>
#include <concepts>
#include <initializer_list>
#include <memory>
#include <memory_resource>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "indirect.hh"

using namespace mylib;
using namespace mylib::tests;

namespace {

struct ICounter {
    inline static int copy_ctor_count = 0;
    inline static int move_ctor_count = 0;
    inline static int copy_assign_count = 0;
    inline static int alive = 0;
    int v = 0;
    ICounter() { ++alive; }
    ICounter(int x) : v(x) { ++alive; }
    ICounter(const ICounter& o) : v(o.v) { ++copy_ctor_count; ++alive; }
    ICounter(ICounter&& o) noexcept : v(o.v) { o.v = -1; ++move_ctor_count; ++alive; }
    ICounter& operator=(const ICounter& o) { v = o.v; ++copy_assign_count; return *this; }
    ICounter& operator=(ICounter&&) noexcept = default;
    ~ICounter() { --alive; }
};

struct Int {
    int v;
    Int() : v(0) {}
    Int(int x) : v(x) {}
    auto operator<=>(const Int&) const = default;
};

struct InitList {
    int sum;
    InitList() : sum(0) {}
    InitList(std::initializer_list<int> il, int extra) {
        sum = extra;
        for (int x : il) sum += x;
    }
};

struct ForwardDecl;
struct Holder { indirect<ForwardDecl> val; };
struct Forest { std::vector<indirect<ForwardDecl>> nodes; };
struct ForwardDecl : Int {
    std::string tag;
    ForwardDecl() = default;
    ForwardDecl(int x, std::string t) : Int(x), tag(std::move(t)) {}
};

} // anonymous namespace

namespace mylib::tests {

void test_indirect_basic() {
    // default ctor
    {
        indirect<Int> x;
        assert(x->v == 0);
        assert(!x.valueless_after_move());
    }
    // allocator default ctor
    {
        std::allocator<Int> al;
        indirect<Int> x(std::allocator_arg, al);
        assert(x->v == 0);
        assert(x.get_allocator() == al);
    }
    // value ctor (rvalue)
    {
        indirect<Int> x(Int(42));
        assert(x->v == 42);
    }
    // value ctor (lvalue)
    {
        Int a(7);
        indirect<Int> x(a);
        assert(x->v == 7);
        assert(a.v == 7);
    }
    // allocator value ctor
    {
        std::allocator<Int> al;
        indirect<Int> x(std::allocator_arg, al, Int(99));
        assert(x->v == 99);
        assert(x.get_allocator() == al);
    }
    // in_place_t ctor
    {
        indirect<Int> x(std::in_place, 55);
        assert(x->v == 55);
    }
    // allocator in_place_t ctor
    {
        std::allocator<Int> al;
        indirect<Int> x(std::allocator_arg, al, std::in_place, 22);
        assert(x->v == 22);
        assert(x.get_allocator() == al);
    }
    // initializer_list ctor
    {
        indirect<InitList> x(std::in_place, {1, 2, 3, 4}, 10);
        assert(x->sum == 20);
    }
    // copy ctor
    {
        indirect<Int> a(Int(42));
        indirect<Int> b(a);
        assert(b->v == 42);
        assert(a->v == 42);
    }
    // move ctor (std::allocator: steal)
    {
        indirect<Int> a(Int(11));
        indirect<Int> b(std::move(a));
        assert(b->v == 11);
        assert(a.valueless_after_move());
    }
    // copy assignment
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(Int(2));
        b = a;
        assert(b->v == 1);
        assert(a->v == 1);
    }
    // move assignment (std::allocator: steal)
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(Int(2));
        b = std::move(a);
        assert(b->v == 1);
        assert(a.valueless_after_move());
    }
    // self assignment
    {
        indirect<Int> a(Int(42));
        a = a;
        assert(a->v == 42);
        a = std::move(a);
        assert(a->v == 42);
    }
    // value assignment (non-valueless)
    {
        indirect<Int> a(Int(1));
        a = Int(99);
        assert(a->v == 99);
    }
    // value assignment (valueless target)
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(std::move(a));
        a = Int(77);
        assert(a->v == 77);
        assert(!a.valueless_after_move());
    }
    // swap
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(Int(2));
        a.swap(b);
        assert(a->v == 2);
        assert(b->v == 1);
        swap(a, b);
        assert(a->v == 1);
        assert(b->v == 2);
    }
    // observer ref-qualifiers
    {
        indirect<Int> a(Int(42));
        const auto& cr = a;
        assert(cr->v == 42);
        Int moved = *std::move(a);
        assert(moved.v == 42);
    }
    // relational operators (both valued)
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(Int(2));
        assert(a < b);
        assert(b > a);
        assert(a != b);
        assert(a == a);
    }
    // relational operators (one valueless)
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(std::move(a));
        assert(a.valueless_after_move());
        assert(a != b);
        assert(a < b);
    }
    // relational operators (both valueless)
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(Int(2));
        indirect<Int> c(std::move(a));
        indirect<Int> d(std::move(b));
        assert(a.valueless_after_move());
        assert(b.valueless_after_move());
        assert(!c.valueless_after_move());
        assert(!d.valueless_after_move());
        // a and b are both valueless -> equal
        assert(a == b);
        assert(!(a < b));
    }
    // comparison with T
    {
        indirect<Int> a(Int(5));
        assert(a == 5);
        assert(a != 3);
        assert(a > 3);
        assert(a < 7);
        // valueless vs T
        indirect<Int> b(std::move(a));
        assert(a.valueless_after_move());
        assert(a != 5);   // valueless == T returns false, so != true
        assert(a < 5);    // valueless < any T
    }
    // copy construction counters
    {
        ICounter::copy_ctor_count = 0;
        ICounter::move_ctor_count = 0;
        ICounter c(5);
        indirect<ICounter> a(c);
        assert(ICounter::copy_ctor_count == 1);
        assert(ICounter::move_ctor_count == 0);
        ICounter::copy_ctor_count = 0;
        indirect<ICounter> b(ICounter(5));
        assert(ICounter::move_ctor_count == 1);
        assert(ICounter::copy_ctor_count == 0);
        ICounter::copy_ctor_count = 0;
        ICounter::move_ctor_count = 0;
        indirect<ICounter> cc(ICounter(5));
        indirect<ICounter> d(cc);
        assert(ICounter::copy_ctor_count == 1);
        assert(ICounter::move_ctor_count == 1);
    }
    // move ctor: steal — no copy/move of ICounter
    {
        ICounter::alive = 0;
        ICounter::copy_ctor_count = 0;
        ICounter::move_ctor_count = 0;
        {
            indirect<ICounter> a(std::in_place, 5);
            assert(ICounter::alive == 1);
            indirect<ICounter> b(std::move(a));
            assert(ICounter::copy_ctor_count == 0);
            assert(ICounter::move_ctor_count == 0);
            assert(a.valueless_after_move());
            assert(b->v == 5);
        }
        assert(ICounter::alive == 0);
    }
    // copy assignment: same allocator -> copy-assign (not destroy+construct)
    {
        ICounter::copy_ctor_count = 0;
        ICounter::copy_assign_count = 0;
        indirect<ICounter> a(std::in_place, 5);
        indirect<ICounter> b(std::in_place, 10);
        b = a;
        assert(b->v == 5);
        assert(ICounter::copy_assign_count == 1);
        assert(ICounter::copy_ctor_count == 0);
    }
    // pmr: unequal allocators -> move construct calls move-construct
    {
        unsigned char buf1[4096], buf2[4096];
        std::pmr::monotonic_buffer_resource mbr1(buf1, sizeof(buf1));
        std::pmr::monotonic_buffer_resource mbr2(buf2, sizeof(buf2));
        std::pmr::polymorphic_allocator<Int> a1(&mbr1), a2(&mbr2);
        indirect<Int, std::pmr::polymorphic_allocator<Int>>
            p(std::allocator_arg, a1, Int(4));
        assert(p->v == 4);
        indirect<Int, std::pmr::polymorphic_allocator<Int>>
            q(std::allocator_arg, a2, std::move(p));
        assert(q->v == 4);
        assert(!p.valueless_after_move());
    }
    // pmr: unequal allocators -> move assign calls move-construct
    {
        unsigned char buf1[4096], buf2[4096];
        std::pmr::monotonic_buffer_resource mbr1(buf1, sizeof(buf1));
        std::pmr::monotonic_buffer_resource mbr2(buf2, sizeof(buf2));
        std::pmr::polymorphic_allocator<Int> a1(&mbr1), a2(&mbr2);
        indirect<Int, std::pmr::polymorphic_allocator<Int>>
            p(std::allocator_arg, a1, Int(5));
        indirect<Int, std::pmr::polymorphic_allocator<Int>>
            q(std::allocator_arg, a2, Int(6));
        assert(p->v == 5);
        assert(q->v == 6);
        q = std::move(p);
        assert(q->v == 5);
        assert(!p.valueless_after_move());
    }
    // deduction guides
    {
        indirect a(42);
        static_assert(std::same_as<decltype(a), indirect<int>>);
        assert(*a == 42);
        std::allocator<long> al;
        indirect b(std::allocator_arg, al, 42L);
        static_assert(std::same_as<decltype(b), indirect<long, std::allocator<long>>>);
        assert(*b == 42L);
    }
    // valueless recovery
    {
        indirect<Int> a(Int(1));
        indirect<Int> b(std::move(a));
        assert(a.valueless_after_move());
        a = indirect<Int>(Int(8));
        assert(!a.valueless_after_move());
        assert(a->v == 8);
    }
    // get_allocator
    {
        std::allocator<Int> al;
        indirect<Int> a(std::allocator_arg, al, Int(1));
        assert(a.get_allocator() == al);
    }
}

void test_indirect_incomplete() {
    {
        Holder h;
        assert(h.val->v == 0);
        assert(!h.val.valueless_after_move());
    }
    {
        Holder h;
        h.val = indirect<ForwardDecl>(ForwardDecl(7, "abc"));
        assert(h.val->v == 7);
        h.val->tag = "changed";
        assert(h.val->tag == "changed");
    }
    {
        Holder h;
        h.val = indirect<ForwardDecl>(ForwardDecl(3, "copy"));
        Holder h2 = h;
        assert(h2.val->v == 3);
        assert(h2.val->tag == "copy");
    }
    {
        Holder h;
        h.val = indirect<ForwardDecl>(ForwardDecl(11, "move"));
        Holder h2 = std::move(h);
        assert(h2.val->v == 11);
        assert(h.val.valueless_after_move());
    }
    {
        Forest f;
        f.nodes.emplace_back(std::in_place, 1, "one");
        f.nodes.emplace_back(std::in_place, 2, "two");
        f.nodes.emplace_back(ForwardDecl(3, "three"));
        assert(f.nodes.size() == 3);
        assert(f.nodes[0]->v == 1);
        assert(f.nodes[1]->v == 2);
        assert(f.nodes[2]->v == 3);
    }
}

} // namespace mylib::tests
