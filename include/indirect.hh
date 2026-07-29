#pragma once

#include <compare>
#include <concepts>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace mylib {

template<typename T, typename Allocator = std::allocator<T>>
class indirect;

namespace details {

template<typename U>
inline constexpr bool is_in_place_type_t_specialization_v = false;
template<typename U>
inline constexpr bool is_in_place_type_t_specialization_v<std::in_place_type_t<U>> = true;

template<typename>
inline constexpr bool is_specialization_of_indirect_v = false;
template<typename T, typename A>
inline constexpr bool is_specialization_of_indirect_v<indirect<T, A>> = true;

template<typename T, typename U>
consteval bool synth_three_way_nothrow(const T* t = nullptr, const U* u = nullptr) noexcept {
    if constexpr (std::three_way_comparable_with<T, U>) {
        return noexcept(*t <=> *u);
    } else {
        return noexcept(*t < *u) && noexcept(*u < *t);
    }
}

inline constexpr struct synth_three_way_fn {
    template<typename T, typename U>
    static constexpr auto operator()(const T& t, const U& u) noexcept(synth_three_way_nothrow<T, U>()) {
        if constexpr (std::three_way_comparable_with<T, U>) {
            return t <=> u;
        } else {
            if (t < u) return std::weak_ordering::less;
            if (u < t) return std::weak_ordering::greater;
            return std::weak_ordering::equivalent;
        }
    }
} synth_three_way;

template<typename T, typename U>
using synth_three_way_result = decltype(synth_three_way(std::declval<const T&>(), std::declval<const U&>()));

} // namespace mylib::details

template<typename T, typename Allocator>
class indirect
{
    static_assert(std::is_same_v<typename std::allocator_traits<Allocator>::value_type, T>,
                  "allocator_traits<Allocator>::value_type must be the same type as T");
    static_assert(std::is_object_v<T>, "T must be an object type");
    static_assert(!std::is_array_v<T>, "T must not be an array type");
    static_assert(std::is_same_v<std::remove_cv_t<T>, T>, "T must not be cv-qualified");
    static_assert(!std::is_same_v<T, std::in_place_t>, "T must not be in_place_t");
    static_assert(!details::is_in_place_type_t_specialization_v<T>,
                  "T must not be a specialization of in_place_type_t");

    using traits = std::allocator_traits<Allocator>;

public:
    using value_type = T;
    using allocator_type = Allocator;
    using pointer = traits::pointer;
    using const_pointer = traits::const_pointer;

    // ---------------------------------------------------------------------------
    // [indirect.ctor], constructors
    // ---------------------------------------------------------------------------

    constexpr explicit indirect() requires std::default_initializable<Allocator>
        : p(make_owned())
    {
        static_assert(std::is_default_constructible_v<T>);
    }

    constexpr explicit indirect(std::allocator_arg_t, const Allocator& a)
        : alloc(a), p(make_owned())
    {
        static_assert(std::is_default_constructible_v<T>);
    }

    constexpr indirect(const indirect& other)
        : alloc(traits::select_on_container_copy_construction(other.alloc)),
          p(!other.valueless_after_move() ? make_owned(*other) : nullptr)
    {
        static_assert(std::is_copy_constructible_v<T>);
    }

    constexpr indirect(std::allocator_arg_t, const Allocator& a, const indirect& other)
        : alloc(a), p(!other.valueless_after_move() ? make_owned(*other) : nullptr)
    {
        static_assert(std::is_copy_constructible_v<T>);
    }

    constexpr indirect(indirect&& other) noexcept
        : alloc(std::move(other.alloc)), p(std::exchange(other.p, nullptr))
    {}

    constexpr indirect(std::allocator_arg_t, const Allocator& a, indirect&& other)
        noexcept(traits::is_always_equal::value)
        : alloc(a), p(!other.valueless_after_move() ? (alloc == other.alloc ? std::exchange(other.p, nullptr) : make_owned(*std::move(other))) : nullptr)
    {
        if constexpr (!traits::is_always_equal::value) {
            static_assert(std::is_move_constructible_v<T>);
        }
    }

    template<typename U = T>
        requires (!std::same_as<std::remove_cvref_t<U>, indirect>)
              && (!std::same_as<std::remove_cvref_t<U>, std::in_place_t>)
              && std::is_constructible_v<T, U>
              && std::default_initializable<Allocator>
    constexpr explicit indirect(U&& u) : p(make_owned(std::forward<U>(u))) {}

    template<typename U = T>
        requires (!std::same_as<std::remove_cvref_t<U>, indirect>)
              && (!std::same_as<std::remove_cvref_t<U>, std::in_place_t>)
              && std::is_constructible_v<T, U>
    constexpr explicit indirect(std::allocator_arg_t, const Allocator& a, U&& u)
        : alloc(a), p(make_owned(std::forward<U>(u)))
    {}

    template<typename... Us>
        requires std::is_constructible_v<T, Us...>
              && std::is_default_constructible_v<Allocator>
    constexpr explicit indirect(std::in_place_t, Us&&... us)
        : p(make_owned(std::forward<Us>(us)...))
    {}

    template<typename... Us>
        requires std::is_constructible_v<T, Us...>
    constexpr explicit indirect(std::allocator_arg_t, const Allocator& a, std::in_place_t, Us&&... us)
        : alloc(a), p(make_owned(std::forward<Us>(us)...))
    {}

    template<typename I, typename... Us>
        requires std::is_constructible_v<T, std::initializer_list<I>&, Us...>
              && std::is_default_constructible_v<Allocator>
    constexpr explicit indirect(std::in_place_t, std::initializer_list<I> ilist, Us&&... us)
        : p(make_owned(ilist, std::forward<Us>(us)...))
    {}

    template<typename I, typename... Us>
        requires std::is_constructible_v<T, std::initializer_list<I>&, Us...>
    constexpr explicit indirect(std::allocator_arg_t, const Allocator& a,
                                std::in_place_t, std::initializer_list<I> ilist, Us&&... us)
        : alloc(a), p(make_owned(ilist, std::forward<Us>(us)...))
    {}

    // ---------------------------------------------------------------------------
    // [indirect.dtor], destructor
    // ---------------------------------------------------------------------------

    constexpr ~indirect() { destroy_owned(); }

    // ---------------------------------------------------------------------------
    // [indirect.assign], assignment
    // ---------------------------------------------------------------------------

    constexpr indirect& operator=(const indirect& other) {
        static_assert(std::is_copy_assignable_v<T>);
        static_assert(std::is_copy_constructible_v<T>);
        if (this == &other) {
            return *this;
        }
        constexpr bool propagate = traits::propagate_on_container_copy_assignment::value;
        if (other.valueless_after_move()) {
            destroy_owned();
            if constexpr (propagate) {
                alloc = other.alloc;
            }
            return *this;
        }
        if (!propagate && alloc == other.alloc && !valueless_after_move()) {
            *(*this) = *other;
            return *this;
        }
        const Allocator& new_alloc = propagate ? other.alloc : alloc;
        pointer new_p = make_owned_raw(new_alloc, *other);
        destroy_owned();
        p = new_p;
        if constexpr (propagate) {
            alloc = new_alloc;
        }
        return *this;
    }

    constexpr indirect& operator=(indirect&& other)
        noexcept(traits::propagate_on_container_move_assignment::value || traits::is_always_equal::value)
    {
        if constexpr (!traits::propagate_on_container_move_assignment::value
                   && !traits::is_always_equal::value) {
            static_assert(std::is_move_constructible_v<T>);
        }
        if (this == &other) {
            return *this;
        }
        constexpr bool propagate = traits::propagate_on_container_move_assignment::value;
        if (other.valueless_after_move()) {
            destroy_owned();
            if constexpr (propagate) {
                alloc = other.alloc;
            }
            return *this;
        }
        if (propagate || alloc == other.alloc) {
            destroy_owned();
            p = std::exchange(other.p, nullptr);
            if constexpr (propagate) {
                alloc = other.alloc;
            }
        } else {
            pointer new_p = make_owned_raw(alloc, *std::move(other));
            destroy_owned();
            p = new_p;
        }
        return *this;
    }

    template<typename U = T>
        requires (!std::same_as<std::remove_cvref_t<U>, indirect>)
              && std::is_constructible_v<T, U>
              && std::is_assignable_v<T&, U>
    constexpr indirect& operator=(U&& u) {
        if (!p) {
            p = make_owned(std::forward<U>(u));
        } else {
            *p = std::forward<U>(u);
        }
        return *this;
    }

    // ---------------------------------------------------------------------------
    // [indirect.obs], observers
    // ---------------------------------------------------------------------------

    constexpr auto operator*() const &  noexcept -> const T&      pre (p != nullptr) { return *p; }
    constexpr auto operator*() &        noexcept -> T&            pre (p != nullptr) { return *p; }
    constexpr auto operator*() const && noexcept -> const T&&     pre (p != nullptr) { return std::move(*p); }
    constexpr auto operator*() &&       noexcept -> T&&           pre (p != nullptr) { return std::move(*p); }
    constexpr auto operator->() const   noexcept -> const_pointer pre (p != nullptr) { return p; }
    constexpr auto operator->()         noexcept -> pointer       pre (p != nullptr) { return p; }
    constexpr bool valueless_after_move() const noexcept { return p == nullptr; }
    constexpr allocator_type get_allocator() const noexcept { return alloc; }

    // ---------------------------------------------------------------------------
    // [indirect.swap], swap
    // ---------------------------------------------------------------------------

    constexpr void swap(indirect& other)
        noexcept(traits::propagate_on_container_swap::value || traits::is_always_equal::value)
        pre (traits::propagate_on_container_swap::value || this->alloc == other.alloc)
    {
        std::ranges::swap(p, other.p);
        if constexpr (traits::propagate_on_container_swap::value) {
            std::ranges::swap(alloc, other.alloc);
        }
    }

    friend constexpr void swap(indirect& lhs, indirect& rhs) noexcept(noexcept(lhs.swap(rhs))) {
        contract_assert(traits::propagate_on_container_swap::value || lhs.alloc == rhs.alloc);
        lhs.swap(rhs);
    }

    // ---------------------------------------------------------------------------
    // [indirect.relops], relational operators
    // ---------------------------------------------------------------------------

    template<typename U, typename AA>
    friend constexpr bool operator==(const indirect& lhs, const indirect<U, AA>& rhs)
        noexcept(noexcept(*lhs == *rhs))
    {
        if (lhs.valueless_after_move() || rhs.valueless_after_move()) {
            return lhs.valueless_after_move() == rhs.valueless_after_move();
        }
        return *lhs == *rhs;
    }

    template<typename U, typename AA>
    friend constexpr auto operator<=>(const indirect& lhs, const indirect<U, AA>& rhs)
        -> details::synth_three_way_result<T, U>
    {
        if (lhs.valueless_after_move() || rhs.valueless_after_move()) {
            return !lhs.valueless_after_move() <=> !rhs.valueless_after_move();
        }
        return details::synth_three_way(*lhs, *rhs);
    }

    // ---------------------------------------------------------------------------
    // [indirect.comp.with.t], comparison with T
    // ---------------------------------------------------------------------------

    template<typename U>
    friend constexpr bool operator==(const indirect& lhs, const U& rhs)
        noexcept(noexcept(*lhs == rhs))
    {
        if (lhs.valueless_after_move()) {
            return false;
        }
        return *lhs == rhs;
    }

    template<typename U>
        requires (!details::is_specialization_of_indirect_v<std::remove_cvref_t<U>>)
    friend constexpr auto operator<=>(const indirect& lhs, const U& rhs)
        -> details::synth_three_way_result<T, U>
    {
        if (lhs.valueless_after_move()) {
            return std::strong_ordering::less;
        }
        return details::synth_three_way(*lhs, rhs);
    }

private:
    template<typename... Args>
    constexpr pointer make_owned(Args&&... args) {
        return make_owned_raw(alloc, std::forward<Args>(args)...);
    }

    template<typename... Args>
    static constexpr pointer make_owned_raw(Allocator a, Args&&... args) {
        pointer np = traits::allocate(a, 1);
        try {
            traits::construct(a, std::to_address(np), std::forward<Args>(args)...);
        } catch (...) {
            traits::deallocate(a, np, 1);
            throw;
        }
        return np;
    }

    constexpr void destroy_owned() noexcept {
        if (!valueless_after_move()) {
            traits::destroy(alloc, std::to_address(p));
            traits::deallocate(alloc, p, 1);
            p = nullptr;
        }
    }

    [[no_unique_address]] Allocator alloc = Allocator();
    pointer p = nullptr;
};

// deduction guides
template<typename Value>
indirect(Value) -> indirect<Value>;

template<typename Alloc, typename Value>
indirect(std::allocator_arg_t, Alloc, Value)
    -> indirect<Value, typename std::allocator_traits<Alloc>::template rebind_alloc<Value>>;

} // namespace mylib

// ---------------------------------------------------------------------------
// [indirect.hash], hash support
// ---------------------------------------------------------------------------

template<typename T, typename Allocator>
    requires requires (const T& t) { std::hash<T>{}(t); }
struct std::hash<mylib::indirect<T, Allocator>> {
    using argument_type = mylib::indirect<T, Allocator>;
    using result_type = size_t;

    result_type operator()(const argument_type& i) const noexcept(noexcept(std::hash<T>{}(*i))) {
        return i.valueless_after_move() ? 0uz : std::hash<T>{}(*i);
    }
};
