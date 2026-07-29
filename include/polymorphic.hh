#pragma once

#include <concepts>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace mylib {

namespace details {

template<typename T>
inline constexpr bool is_in_place_type_t_specialization_v = false;
template<typename U>
inline constexpr bool is_in_place_type_t_specialization_v<std::in_place_type_t<U>> = true;

template<typename T, typename Allocator>
class cell_base
{
public:
    cell_base(const cell_base&) = delete;
    cell_base(cell_base&&) = delete;
    cell_base& operator=(const cell_base&) = delete;
    cell_base& operator=(cell_base&&) = delete;

    using pointer = std::allocator_traits<Allocator>::pointer;
    using const_pointer = std::allocator_traits<Allocator>::const_pointer;

    constexpr cell_base* clone(const Allocator& a) const { return do_clone(*this, a); }
    constexpr cell_base* move_clone(const Allocator& a) { return do_move_clone(*this, a); }
    constexpr void destroy(const Allocator& a) noexcept { do_destroy(*this, a); }

    constexpr pointer get() noexcept { return ptr; }
    constexpr const_pointer get() const noexcept { return ptr; }

protected:
    constexpr cell_base() = default;
    constexpr ~cell_base() = default;
    pointer ptr = nullptr;
    auto (*do_clone)(const cell_base&, const Allocator& a) -> cell_base* = nullptr;
    auto (*do_move_clone)(cell_base&, const Allocator& a) -> cell_base* = nullptr;
    void (*do_destroy)(cell_base&, const Allocator& a) noexcept = nullptr;
};

template<typename U, typename T, typename Allocator>
class cell final : public cell_base<T, Allocator>
{
    struct private_tag {
        constexpr private_tag(const private_tag&) = default;
        constexpr private_tag& operator=(const private_tag&) = default;
    private:
        friend cell;
        constexpr explicit private_tag() = default;
    };
public:
    cell() = delete;
    cell(const cell&) = delete;
    cell(cell&&) = delete;
    cell& operator=(const cell&) = delete;
    cell& operator=(cell&&) = delete;

    using base = cell_base<T, Allocator>;
    using pointer = base::pointer;

    template<typename... Args>
    constexpr explicit cell(private_tag, Args&&... args)
        : base(), obj(std::forward<Args>(args)...)
    {
        this->ptr = std::pointer_traits<pointer>::pointer_to(static_cast<T&>(obj));
        this->do_clone = &clone_impl;
        this->do_move_clone = &move_clone_impl;
        this->do_destroy = &destroy_impl;
    }

    template<typename... Args>
    static constexpr cell* create(const Allocator& a, Args&&... args) {
        using CA = std::allocator_traits<Allocator>::template rebind_alloc<cell>;
        using CAT = std::allocator_traits<Allocator>::template rebind_traits<cell>;
        using P = CAT::pointer;
        CA ca(a);
        P p = CAT::allocate(ca, 1);
        cell* raw = std::to_address(p);
        try {
            CAT::construct(ca, raw, private_tag{}, std::forward<Args>(args)...);
        } catch (...) {
            CAT::deallocate(ca, p, 1);
            throw;
        }
        return raw;
    }

private:
    static constexpr base* clone_impl(const base& self, const Allocator& a) {
        return create(a, static_cast<const cell&>(self).obj);
    }

    static constexpr base* move_clone_impl(base& self, const Allocator& a) {
        return create(a, static_cast<cell&&>(self).obj);
    }

    static constexpr void destroy_impl(base& self, const Allocator& a) noexcept {
        using CA = std::allocator_traits<Allocator>::template rebind_alloc<cell>;
        using CAT = std::allocator_traits<Allocator>::template rebind_traits<cell>;
        using P = CAT::pointer;
        CA ca(a);
        cell* raw = std::addressof(static_cast<cell&>(self));
        P p = std::pointer_traits<P>::pointer_to(*raw);
        CAT::destroy(ca, raw);
        CAT::deallocate(ca, p, 1);
    }

    U obj;
};

} // namespace mylib::details

template<typename T, typename Allocator = std::allocator<T>>
class polymorphic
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
    using cell_base = details::cell_base<T, Allocator>;
    template<std::derived_from<T> U>
    using cell = details::cell<U, T, Allocator>;

public:
    using value_type = T;
    using allocator_type = Allocator;
    using pointer = traits::pointer;
    using const_pointer = traits::const_pointer;

    // ---------------------------------------------------------------------------
    // [polymorphic.ctor], constructors
    // ---------------------------------------------------------------------------

    constexpr explicit polymorphic()
        requires std::default_initializable<Allocator>
        : alloc(), cell_ptr(cell<T>::create(alloc))
    {
        static_assert(std::is_copy_constructible_v<T>);
    }

    constexpr explicit polymorphic(std::allocator_arg_t, const Allocator& a)
        : alloc(a), cell_ptr(cell<T>::create(alloc))
    {
        static_assert(std::is_default_constructible_v<T>);
        static_assert(std::is_copy_constructible_v<T>);
    }

    constexpr polymorphic(const polymorphic& other)
        : alloc(traits::select_on_container_copy_construction(other.alloc)),
          cell_ptr(other.cell_ptr ? other.cell_ptr->clone(alloc) : nullptr)
    {}

    constexpr polymorphic(std::allocator_arg_t, const Allocator& a, const polymorphic& other)
        : alloc(a), cell_ptr(other.cell_ptr ? other.cell_ptr->clone(alloc) : nullptr)
    {}

    constexpr polymorphic(polymorphic&& other) noexcept
        : alloc(std::move(other.alloc)), cell_ptr(std::exchange(other.cell_ptr, nullptr))
    {}

    constexpr polymorphic(std::allocator_arg_t, const Allocator& a, polymorphic&& other)
        noexcept(traits::is_always_equal::value)
        : alloc(a),
          cell_ptr(other.cell_ptr ? (alloc == other.alloc ? std::exchange(other.cell_ptr, nullptr) : other.cell_ptr->move_clone(alloc)) : nullptr)
    {}

    template<typename U = T>
        requires (!std::same_as<std::remove_cvref_t<U>, polymorphic>)
              && std::derived_from<std::remove_cvref_t<U>, T>
              && std::is_constructible_v<std::remove_cvref_t<U>, U>
              && std::is_copy_constructible_v<std::remove_cvref_t<U>>
              && (!details::is_in_place_type_t_specialization_v<std::remove_cvref_t<U>>)
              && std::is_default_constructible_v<Allocator>
    constexpr explicit polymorphic(U&& u)
        : alloc(), cell_ptr(cell<std::remove_cvref_t<U>>::create(alloc, std::forward<U>(u)))
    {}

    template<typename U = T>
        requires (!std::same_as<std::remove_cvref_t<U>, polymorphic>)
              && std::derived_from<std::remove_cvref_t<U>, T>
              && std::is_constructible_v<std::remove_cvref_t<U>, U>
              && std::is_copy_constructible_v<std::remove_cvref_t<U>>
              && (!details::is_in_place_type_t_specialization_v<std::remove_cvref_t<U>>)
    constexpr explicit polymorphic(std::allocator_arg_t, const Allocator& a, U&& u)
        : alloc(a), cell_ptr(cell<std::remove_cvref_t<U>>::create(alloc, std::forward<U>(u)))
    {}

    template<typename U, typename... Ts>
        requires std::same_as<std::remove_cvref_t<U>, U>
              && std::derived_from<U, T>
              && std::is_constructible_v<U, Ts...>
              && std::is_copy_constructible_v<U>
              && std::is_default_constructible_v<Allocator>
    constexpr explicit polymorphic(std::in_place_type_t<U>, Ts&&... ts)
        : alloc(), cell_ptr(cell<U>::create(alloc, std::forward<Ts>(ts)...))
    {}

    template<typename U, typename... Ts>
        requires std::same_as<std::remove_cvref_t<U>, U>
              && std::derived_from<U, T>
              && std::is_constructible_v<U, Ts...>
              && std::is_copy_constructible_v<U>
    constexpr explicit polymorphic(std::allocator_arg_t, const Allocator& a,
                                   std::in_place_type_t<U>, Ts&&... ts)
        : alloc(a), cell_ptr(cell<U>::create(alloc, std::forward<Ts>(ts)...))
    {}

    template<typename U, typename I, typename... Us>
        requires std::same_as<std::remove_cvref_t<U>, U>
              && std::derived_from<U, T>
              && std::is_constructible_v<U, std::initializer_list<I>&, Us...>
              && std::is_copy_constructible_v<U>
              && std::is_default_constructible_v<Allocator>
    constexpr explicit polymorphic(std::in_place_type_t<U>, std::initializer_list<I> ilist, Us&&... us)
        : alloc(), cell_ptr(cell<U>::create(alloc, ilist, std::forward<Us>(us)...))
    {}

    template<typename U, typename I, typename... Us>
        requires std::same_as<std::remove_cvref_t<U>, U>
              && std::derived_from<U, T>
              && std::is_constructible_v<U, std::initializer_list<I>&, Us...>
              && std::is_copy_constructible_v<U>
    constexpr explicit polymorphic(std::allocator_arg_t, const Allocator& a,
                                   std::in_place_type_t<U>, std::initializer_list<I> ilist, Us&&... us)
        : alloc(a), cell_ptr(cell<U>::create(alloc, ilist, std::forward<Us>(us)...))
    {}

    // ---------------------------------------------------------------------------
    // [polymorphic.dtor], destructor
    // ---------------------------------------------------------------------------

    constexpr ~polymorphic() {
        if (cell_ptr) {
            cell_ptr->destroy(alloc);
        }
    }

    // ---------------------------------------------------------------------------
    // [polymorphic.assign], assignment
    // ---------------------------------------------------------------------------

    constexpr polymorphic& operator=(const polymorphic& other) {
        if (this == &other) {
            return *this;
        }
        constexpr bool propagate = traits::propagate_on_container_copy_assignment::value;
        const Allocator& new_alloc = propagate ? other.alloc : alloc;
        cell_base* new_cell = nullptr;
        if (other.cell_ptr) {
            new_cell = other.cell_ptr->clone(new_alloc);
        }
        if (cell_ptr) {
            cell_ptr->destroy(alloc);
        }
        cell_ptr = new_cell;
        if constexpr (propagate) {
            alloc = new_alloc;
        }
        return *this;
    }

    constexpr polymorphic& operator=(polymorphic&& other)
        noexcept(traits::propagate_on_container_move_assignment::value || traits::is_always_equal::value)
    {
        if (this == &other) {
            return *this;
        }
        constexpr bool propagate = traits::propagate_on_container_move_assignment::value;
        if (!other.cell_ptr) {
            if (cell_ptr) {
                cell_ptr->destroy(alloc);
            }
            cell_ptr = nullptr;
            if constexpr (propagate) {
                alloc = other.alloc;
            }
            return *this;
        }
        if (propagate || alloc == other.alloc) {
            cell_base* old = cell_ptr;
            cell_ptr = other.cell_ptr;
            other.cell_ptr = nullptr;
            if (old) {
                old->destroy(alloc);
            }
            if constexpr (propagate) {
                alloc = other.alloc;
            }
        } else {
            cell_base* new_cell = other.cell_ptr->move_clone(alloc);
            if (cell_ptr) {
                cell_ptr->destroy(alloc);
            }
            cell_ptr = new_cell;
        }
        return *this;
    }

    // ---------------------------------------------------------------------------
    // [polymorphic.obs], observers
    // ---------------------------------------------------------------------------

    constexpr const T& operator*() const noexcept pre (cell_ptr != nullptr) { return *cell_ptr->get(); }
    constexpr T& operator*() noexcept pre (cell_ptr != nullptr) { return *cell_ptr->get(); }
    constexpr const_pointer operator->() const noexcept pre (cell_ptr != nullptr) { return cell_ptr->get(); }
    constexpr pointer operator->() noexcept pre (cell_ptr != nullptr) { return cell_ptr->get(); }
    constexpr bool valueless_after_move() const noexcept { return cell_ptr == nullptr; }
    constexpr allocator_type get_allocator() const noexcept { return alloc; }

    // ---------------------------------------------------------------------------
    // [polymorphic.swap], swap
    // ---------------------------------------------------------------------------

    constexpr void swap(polymorphic& other)
        noexcept(traits::propagate_on_container_swap::value || traits::is_always_equal::value)
        pre (traits::propagate_on_container_swap::value || this->alloc == other.alloc)
    {
        std::ranges::swap(cell_ptr, other.cell_ptr);
        if constexpr (traits::propagate_on_container_swap::value) {
            std::ranges::swap(alloc, other.alloc);
        }
    }

    friend constexpr void swap(polymorphic& lhs, polymorphic& rhs) noexcept(noexcept(lhs.swap(rhs))) {
        if constexpr (!traits::propagate_on_container_swap::value) {
            contract_assert(lhs.alloc == rhs.alloc);
        }
        lhs.swap(rhs);
    }

private:
    [[no_unique_address]] Allocator alloc = Allocator();
    cell_base* cell_ptr = nullptr;
};

} // namespace mylib
