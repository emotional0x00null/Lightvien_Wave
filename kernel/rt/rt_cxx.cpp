/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
/* Explicit instantiations of libstdc++ templates the engine needs (headers use 'extern template'). */
#include <string>
#include <memory>
template class std::basic_string<char>;
namespace std { bool _Sp_make_shared_tag::_S_eq(const type_info&) noexcept { return false; } }
