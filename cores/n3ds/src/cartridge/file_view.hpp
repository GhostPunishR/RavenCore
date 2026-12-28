#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

// Lecture bornée d'un fichier de jeu. Un jeu 3DS pèse jusqu'à 4 Gio : on n'en
// charge que les morceaux demandés, et l'hôte choisit comment les lire.
namespace ravenemu::n3ds {

// Fichier illisible : abîmé, tronqué ou d'un format non pris en charge.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Fichier chiffré : RavenCore ne contient ni ne demande aucune clé de console.
class EncryptedFileError : public FileError {
public:
    EncryptedFileError();
};

// Le fichier tel que l'hôte le donne. `read` n'est appelée que dans ses bornes.
class ByteSource {
public:
    ByteSource() = default;
    ByteSource(const ByteSource&) = delete;
    ByteSource& operator=(const ByteSource&) = delete;
    virtual ~ByteSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;
    virtual void read(std::uint64_t offset, std::span<std::uint8_t> output) const = 0;
};

// Partie d'un fichier : le fichier entier, une partition, un fichier interne.
class FileView {
public:
    FileView() = default;
    explicit FileView(std::shared_ptr<const ByteSource> source);
    explicit FileView(std::vector<std::uint8_t> bytes);

    [[nodiscard]] std::uint64_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    // Lisent hors des bornes : FileError.
    void read(std::uint64_t offset, std::span<std::uint8_t> output) const;
    [[nodiscard]] std::vector<std::uint8_t> bytes(std::uint64_t offset, std::uint64_t size) const;
    [[nodiscard]] FileView part(std::uint64_t offset, std::uint64_t size) const;

private:
    void require(std::uint64_t offset, std::uint64_t size) const;

    std::shared_ptr<const ByteSource> source_;
    std::uint64_t begin_{};
    std::uint64_t size_{};
};

// Entier petit-boutiste dans un en-tête déjà lu.
template <class T>
[[nodiscard]] T little_endian(std::span<const std::uint8_t> bytes, std::size_t offset) {
    T value = 0;
    for (std::size_t index = 0; index < sizeof(T); ++index)
        value = static_cast<T>(value | static_cast<T>(static_cast<T>(bytes[offset + index]) << (8U * index)));
    return value;
}

} // namespace ravenemu::n3ds
