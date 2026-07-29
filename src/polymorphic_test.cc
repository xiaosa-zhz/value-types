#include "polymorphic_test.hh"

#include <cassert>
#include <concepts>
#include <initializer_list>
#include <memory>
#include <memory_resource>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "polymorphic.hh"

using namespace mylib;

// =============================================================================
// Shared test helpers
// =============================================================================

// ---------------------------------------------------------------------------
// Shared helpers for the incomplete-type test
// ---------------------------------------------------------------------------

namespace {

struct Forward;

struct Holder {
    polymorphic<Forward> child;
};

struct Forest {
    std::vector<polymorphic<Forward>> nodes;
};

struct Base {
    int v = 0;
    Base() = default;
    explicit Base(int x) : v(x) {}
    virtual ~Base() = default;
    virtual int id() const { return v; }
};

struct Forward final : Base {
    std::string tag;
    Forward() = default;
    Forward(int x, std::string t) : Base(x), tag(std::move(t)) {}
    int id() const override { return v + 100; }
};

// ---------------------------------------------------------------------------
// Shared helpers for the recursive-tree test
// ---------------------------------------------------------------------------
struct TreeNode;

struct TreeNode final : Base {
    std::string name;
    std::optional<polymorphic<TreeNode>> child;

    TreeNode() = default;
    TreeNode(int x, std::string n) : Base(x), name(std::move(n)) {}
    int id() const override { return v; }
};

// ---------------------------------------------------------------------------
// Shared helpers for the basic test
// ---------------------------------------------------------------------------
struct Derived : Base {
    std::string s;
    inline static int copy_ctor_count = 0;
    inline static int move_ctor_count = 0;

    Derived() = default;
    Derived(int x, std::string str) : Base(x), s(std::move(str)) {}
    Derived(const Derived& o) : Base(o), s(o.s) { ++copy_ctor_count; }
    Derived(Derived&& o) noexcept : Base(std::move(o)), s(std::move(o.s)) { ++move_ctor_count; }
    int id() const override { return v * 10; }
};

struct Counter {
    inline static int alive = 0;
    int v;
    Counter() : v(0) { ++alive; }
    Counter(int x) : v(x) { ++alive; }
    Counter(const Counter& o) : v(o.v) { ++alive; }
    Counter(Counter&& o) noexcept : v(o.v) { o.v = -1; ++alive; }
    ~Counter() { --alive; }
};

struct CountedBase : Base {
    CountedBase() = default;
    explicit CountedBase(int x) : Base(x) {}
};

struct CountedDerived final : CountedBase {
    Counter c;
    CountedDerived() = default;
    CountedDerived(int x) : CountedBase(x), c(x) {}
};

} // anonymous namespace

// =============================================================================
// Basic functionality (constructors, assignment, swap, valueless, pmr,
// lifetime, constexpr)
// =============================================================================

namespace mylib::tests {

void test_polymorphic_basic() {

    // cell_base has no virtual destructor; cell is final
    static_assert(!std::has_virtual_destructor_v<
                  details::cell_base<Base, std::allocator<Base>>>);
    static_assert(std::is_final_v<
                  details::cell<Derived, Base, std::allocator<Base>>>);

    // default ctor
    {
        polymorphic<Base> p;
        assert(p->id() == 0);
        assert(!p.valueless_after_move());
        assert((*p).v == 0);
    }
    // value ctor from derived rvalue
    {
        polymorphic<Base> p(Derived(7, "hello"));
        assert(p->id() == 70);
        assert((*p).v == 7);
    }
    // value ctor from derived lvalue
    {
        Derived d(3, "world");
        polymorphic<Base> p(d);
        assert(p->id() == 30);
        assert(d.s == "world");
    }
    // in_place_type ctor
    {
        polymorphic<Base> p(std::in_place_type<Derived>, 5, "inplace");
        assert(p->id() == 50);
        assert((*p).v == 5);
    }
    // in_place_type with initializer_list
    {
        struct WithList : Base {
            std::vector<int> xs;
            WithList(std::initializer_list<int> il, int extra) : xs(il) { v = extra; }
            int id() const override { return static_cast<int>(xs.size()) + v; }
        };
        polymorphic<Base> p(std::in_place_type<WithList>, {1, 2, 3}, 4);
        assert(p->id() == 7);
    }
    // copy ctor
    {
        polymorphic<Base> p(Derived(9, "copy"));
        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        polymorphic<Base> q(p);     // clone -> copy ctor of Derived
        assert(q->id() == 90);
        assert(p->id() == 90);
        assert(Derived::copy_ctor_count == 1);
        assert(Derived::move_ctor_count == 0);
    }
    // move ctor (std::allocator, is_always_equal -> steal, no copy/move)
    {
        polymorphic<Base> p(Derived(11, "move"));
        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        polymorphic<Base> q(std::move(p));
        assert(q->id() == 110);
        assert(p.valueless_after_move());
        // steal path: no Derived copy/move ctor invoked
        assert(Derived::copy_ctor_count == 0);
        assert(Derived::move_ctor_count == 0);
    }
    // copy assignment
    {
        polymorphic<Base> p(Derived(1, "a"));
        polymorphic<Base> q(Derived(2, "b"));
        q = p;
        assert(q->id() == 10);
        assert(p->id() == 10);
    }
    // move assignment
    {
        polymorphic<Base> p(Derived(1, "a"));
        polymorphic<Base> q(Derived(2, "b"));
        q = std::move(p);
        assert(q->id() == 10);
        assert(p.valueless_after_move());
    }
    // self assignment
    {
        polymorphic<Base> p(Derived(42, "self"));
        p = p;
        assert(p->id() == 420);
        p = std::move(p);
        assert(p->id() == 420);
    }
    // swap
    {
        polymorphic<Base> p(Derived(1, "a"));
        polymorphic<Base> q(Derived(2, "b"));
        p.swap(q);
        assert(p->id() == 20);
        assert(q->id() == 10);
        swap(p, q);
        assert(p->id() == 10);
        assert(q->id() == 20);
    }
    // valueless recovery
    {
        polymorphic<Base> p(Derived(1, "x"));
        polymorphic<Base> q(std::move(p));
        assert(p.valueless_after_move());
        p = polymorphic<Base>(Derived(8, "reborn"));
        assert(!p.valueless_after_move());
        assert(p->id() == 80);
    }
    // get_allocator
    {
        std::allocator<Base> al;
        polymorphic<Base> p(std::allocator_arg, al, Derived(1, "z"));
        assert(p.get_allocator() == al);
    }
    // lifetime: derived destructor runs
    {
        Counter::alive = 0;
        {
            polymorphic<CountedBase> p(std::in_place_type<CountedDerived>, 5);
            assert(Counter::alive == 1);
        }
        assert(Counter::alive == 0);
    }
    // copy / move tracking
    {
        Counter::alive = 0;
        polymorphic<CountedBase> p(std::in_place_type<CountedDerived>, 5);
        assert(Counter::alive == 1);
        polymorphic<CountedBase> q(p);
        assert(Counter::alive == 2);
        polymorphic<CountedBase> r(std::move(p));
        assert(Counter::alive == 2);
        assert(p.valueless_after_move());
        r = q;
        assert(Counter::alive == 2);
    }
    // pmr: unequal allocators -> move-clone (not steal)
    {
        alignas(std::pmr::monotonic_buffer_resource) unsigned char
            buf1[4096], buf2[4096];
        std::pmr::monotonic_buffer_resource mbr1(buf1, sizeof(buf1));
        std::pmr::monotonic_buffer_resource mbr2(buf2, sizeof(buf2));
        std::pmr::polymorphic_allocator<Base> a1(&mbr1), a2(&mbr2);
        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        polymorphic<Base, std::pmr::polymorphic_allocator<Base>>
            p(std::allocator_arg, a1, Derived(4, "unequal"));
        assert(p->id() == 40);
        // constructing p from Derived rvalue -> move ctor of Derived
        assert(Derived::move_ctor_count == 1);
        assert(Derived::copy_ctor_count == 0);

        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        polymorphic<Base, std::pmr::polymorphic_allocator<Base>>
            q(std::allocator_arg, a2, std::move(p));
        assert(q->id() == 40);
        assert(!p.valueless_after_move());
        // move_clone should move-construct Derived, not copy
        assert(Derived::move_ctor_count == 1);
        assert(Derived::copy_ctor_count == 0);
    }
    // pmr: unequal allocators -> move assignment calls move_clone (not steal)
    {
        alignas(std::pmr::monotonic_buffer_resource) unsigned char
            buf1[4096], buf2[4096];
        std::pmr::monotonic_buffer_resource mbr1(buf1, sizeof(buf1));
        std::pmr::monotonic_buffer_resource mbr2(buf2, sizeof(buf2));
        std::pmr::polymorphic_allocator<Base> a1(&mbr1), a2(&mbr2);
        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        polymorphic<Base, std::pmr::polymorphic_allocator<Base>>
            p(std::allocator_arg, a1, Derived(5, "src"));
        polymorphic<Base, std::pmr::polymorphic_allocator<Base>>
            q(std::allocator_arg, a2, Derived(6, "dst"));
        assert(p->id() == 50);
        assert(q->id() == 60);
        // constructing p and q each move-constructed a Derived
        assert(Derived::move_ctor_count == 2);
        assert(Derived::copy_ctor_count == 0);

        Derived::copy_ctor_count = 0;
        Derived::move_ctor_count = 0;
        q = std::move(p);   // POCM=false, alloc != other.alloc -> move_clone
        assert(q->id() == 50);
        assert(!p.valueless_after_move());
        assert(p->id() == 50);
        // move_clone should move-construct Derived, not copy
        assert(Derived::move_ctor_count == 1);
        assert(Derived::copy_ctor_count == 0);
    }
    // constexpr
    {
        struct CBase {
            int v;
            constexpr CBase(int x) : v(x) {}
            constexpr virtual ~CBase() = default;
            constexpr virtual int f() const { return v; }
        };
        struct CDerived : CBase {
            constexpr CDerived(int x) : CBase(x) {}
            constexpr int f() const override { return v + 1; }
        };
        constexpr auto run = [] {
            polymorphic<CBase> p(std::in_place_type<CDerived>, 41);
            polymorphic<CBase> q(p);
            polymorphic<CBase> r(std::move(p));
            (void)p.valueless_after_move();
            return q->f() + r->f();
        };
        static_assert(run() == 84);
    }
}

// =============================================================================
// Incomplete type support
// =============================================================================

void test_polymorphic_incomplete() {
    // Default-construct a Holder -> polymorphic<Forward> default-constructs
    // Forward (Forward must be complete at this point in the translation unit).
    {
        Holder h;
        assert(h.child->id() == 100);  // Base() v=0, Forward::id -> 0+100
        assert(!h.child.valueless_after_move());
    }
    // Concrete value, copy, move through Holder
    {
        Holder h;
        h.child = polymorphic<Forward>(Forward(7, "abc"));
        assert(h.child->id() == 107);
        assert((*h.child).v == 7);

        Holder h2;
        h2.child = h.child;
        assert(h2.child->id() == 107);

        Holder h3 = std::move(h2);
        assert(h3.child->id() == 107);
        assert(h2.child.valueless_after_move());
    }
    // Vector of polymorphic<Forward>
    {
        Forest f;
        f.nodes.emplace_back(std::in_place_type<Forward>, 1, "one");
        f.nodes.emplace_back(std::in_place_type<Forward>, 2, "two");
        f.nodes.emplace_back(Forward(3, "three"));

        assert(f.nodes.size() == 3);
        assert(f.nodes[0]->id() == 101);
        assert(f.nodes[1]->id() == 102);
        assert(f.nodes[2]->id() == 103);

        Forest f2 = f;
        assert(f2.nodes.size() == 3);
        assert(f2.nodes[2]->id() == 103);

        Forest f3 = std::move(f2);
        assert(f3.nodes[0]->id() == 101);
        assert(f2.nodes.empty());

        f.nodes[0].swap(f.nodes[2]);
        assert(f.nodes[0]->id() == 103);
        assert(f.nodes[2]->id() == 101);
    }
    // valueless-after-move recovery
    {
        polymorphic<Forward> p(Forward(42, "x"));
        polymorphic<Forward> q(std::move(p));
        assert(p.valueless_after_move());
        assert(q->id() == 142);
        p = polymorphic<Forward>(Forward(99, "reborn"));
        assert(p->id() == 199);
    }
    // get_allocator
    {
        std::allocator<Forward> al;
        polymorphic<Forward> p(std::allocator_arg, al, Forward(5, "alloc"));
        assert(p.get_allocator() == al);
        assert(p->id() == 105);
    }
}

// =============================================================================
// Recursive tree (optional<polymorphic<T>> breaks the cycle)
// =============================================================================

void test_polymorphic_recursive() {
    // Build root -> child -> grandchild
    {
        TreeNode root(1, "root");
        root.child = polymorphic<TreeNode>(TreeNode(2, "child"));
        (*root.child)->child = polymorphic<TreeNode>(TreeNode(3, "grandchild"));

        assert(root.id() == 1);
        assert((*root.child)->id() == 2);
        assert((*(*root.child)->child)->id() == 3);
        assert((*(*root.child)->child)->name == "grandchild");

        // deep copy
        TreeNode copy = root;
        assert((*copy.child)->id() == 2);
        assert((*(*copy.child)->child)->id() == 3);
        // independence
        (*(*copy.child)->child)->name = "modified";
        assert((*(*root.child)->child)->name == "grandchild");
        assert((*(*copy.child)->child)->name == "modified");
    }
    // move
    {
        TreeNode root(10, "r");
        root.child = polymorphic<TreeNode>(TreeNode(20, "c"));
        TreeNode moved = std::move(root);
        assert(moved.id() == 10);
        assert((*moved.child)->id() == 20);
        assert(root.child.has_value());
        assert(root.child->valueless_after_move());
    }
}

} // namespace mylib::tests
