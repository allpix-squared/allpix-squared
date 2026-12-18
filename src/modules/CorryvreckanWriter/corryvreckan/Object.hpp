/**
 * @file
 * @brief Definition of Object base class
 *
 * @copyright Copyright (c) 2017-2025 CERN and the Corryvreckan authors.
 * This software is distributed under the terms of the MIT License, copied verbatim in the file "LICENSE.md".
 * In applying this license, CERN does not waive the privileges and immunities granted to it by virtue of its status as an
 * Intergovernmental Organization or submit itself to any jurisdiction.
 * SPDX-License-Identifier: MIT
 */

/**
 * @defgroup Objects Objects
 * @brief Collection of objects passed around between modules
 */

#ifndef CORRYVRECKAN_OBJECT_H
#define CORRYVRECKAN_OBJECT_H

#include "core/module/exceptions.h"

#include <TObject.h>
#include <TRef.h>
#include <TTree.h>

#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <typeindex>
#include <vector>

namespace corryvreckan {

    /**
     * @ingroup Objects
     * @brief Base class for internal objects
     *
     * Generic base class. Every class which inherits from Object can be placed on the clipboard and written out to file.
     */
    class Object : public TObject {

    public:
        friend std::ostream& operator<<(std::ostream& out, const corryvreckan::Object& obj);

        /**
         * @brief Required default constructor
         */
        Object() = default;
        explicit Object(std::string detector_id);
        explicit Object(double timestamp);
        Object(std::string detector_id, double timestamp);

        /**
         * @brief Required virtual destructor
         */
        ~Object() = default;

        /// @{
        /**
         * @brief Use default copy behaviour
         */
        Object(const Object&) = default;
        Object& operator=(const Object&) = default;
        /// @}

        /// @{
        /**
         * @brief Use default move behaviour
         */
        Object(Object&&) = default;
        Object& operator=(Object&&) = default;
        /// @}

        // Methods to get member variables
        const std::string& getDetectorID() const { return detector_id_; }
        const std::string& detectorID() const { return getDetectorID(); }

        double timestamp() const { return timestamp_; }
        void timestamp(double time) { timestamp_ = time; }
        void setTimestamp(double time) { timestamp(time); }

        // Methods to set member variables
        void setDetectorID(std::string detector_id) { detector_id_ = std::move(detector_id); }

        /**
         * @brief ROOT class definition
         */
        ClassDefOverride(Object, 7);

        /**
         * @brief Resolve all the history to standard pointers
         */
        virtual void loadHistory() = 0;
        /**
         * @brief Petrify all the pointers to prepare for persistent storage
         */
        virtual void petrifyHistory() = 0;

        /**
         * @brief Print an ASCII representation of this Object to the given stream
         * @param out Stream to print to
         */
        virtual void print(std::ostream& out) const { out << "<unknown object>"; };

        /**
         * @brief Override function to implement ROOT Print()
         * @warning Should not be used inside the framework but might assist in inspecting ROOT files with these objects.
         */
        void Print(Option_t* /*options*/) const override {
            print(std::cout);
            std::cout << '\n';
        }

    protected:
        // Member variables
        std::string detector_id_;
        double timestamp_{0};

    public:
        template <class T> class BaseWrapper {
        public:
            /**
             * @brief Required default constructor
             */
            BaseWrapper() = default;
            /**
             * @brief Constructor with object pointer to be wrapped
             * @param obj Pointer to object
             */
            explicit BaseWrapper(const T* obj) : ptr_(const_cast<T*>(obj)) {} // NOLINT

            /// @{
            /**
             * @brief Use default copy behaviour
             */
            BaseWrapper(const BaseWrapper& rhs) = default;
            BaseWrapper& operator=(const BaseWrapper& rhs) = default;
            /// @}

            /// @{
            /**
             * @brief Use default move behaviour
             */
            BaseWrapper(BaseWrapper&& rhs) = default;            // NOLINT
            BaseWrapper& operator=(BaseWrapper&& rhs) = default; // NOLINT
            /// @}

            /**
             * @brief Getter function to retrieve pointer from wrapper object
             *
             * This function implements lazy loading and fetches the pointer from the TRef object in case the pointer is not
             * initialized yet
             *
             * @return Pointer to object
             */
            virtual T* get() const = 0;

            /**
             * @brief Function to construct TRef object for wrapped pointer for persistent storage
             *
             * @note A TRef is only constructed if the object the wrapped pointer is referring to has been marked for storage
             */
            void store() { ref_ = get(); }

            ClassDef(BaseWrapper, 1); // NOLINT

        protected:
            /**
             * @brief Required virtual destructor
             */
            virtual ~BaseWrapper() = default;

            mutable T* ptr_{}; //! transient value
            TRef ref_;
        };

        template <class T> class PointerWrapper : public BaseWrapper<T> {
        public:
            /**
             * @brief Required default constructor
             */
            PointerWrapper() = default;

            /**
             * @brief Constructor with object pointer to be wrapped
             * @param obj Pointer to object
             */
            explicit PointerWrapper(const T* obj) : BaseWrapper<T>(obj), loaded_(true) {} // NOLINT

            /**
             * @brief Required virtual destructor
             */
            ~PointerWrapper() override = default;

            /**
             * @brief Explicit copy constructor to avoid copying std::once_flag
             */
            PointerWrapper(const PointerWrapper& rhs) : BaseWrapper<T>(rhs), loaded_(rhs.loaded_.load()) {};

            /**
             * @brief Explicit copy assignment operator to avoid copying std::once_flag
             */
            PointerWrapper& operator=(const PointerWrapper& rhs) {
                loaded_ = rhs.loaded_.load();
                BaseWrapper<T>::operator=(rhs);
                return *this;
            };

            /**
             * @brief Explicit move constructor to avoid copying std::once_flag
             */
            PointerWrapper(PointerWrapper&& rhs) noexcept : BaseWrapper<T>(std::move(rhs)), loaded_(rhs.loaded_.load()) {};

            /**
             * @brief Explicit move assignment to avoid copying std::once_flag
             */
            PointerWrapper& operator=(PointerWrapper&& rhs) noexcept {
                BaseWrapper<T>::operator=(std::move(rhs));
                loaded_ = rhs.loaded_.load();
                return *this;
            };

            /**
             * @brief Implementation of base class lazy loading mechanism with thread-safe call_once
             * @return Pointer to object
             */
            T* get() const override {
                // Lazy loading of pointer from TRef
                if(!this->loaded_) {
                    std::call_once(load_flag_, [&]() {
                        this->ptr_ = static_cast<T*>(this->ref_.GetObject());
                        this->loaded_ = true;
                    });
                }
                return this->ptr_;
            };

            ClassDefOverride(PointerWrapper, 1); // NOLINT

        private:
            mutable std::once_flag load_flag_;       //! transient value
            mutable std::atomic_bool loaded_{false}; //! transient value
        };
    };

    /**
     * @brief Overloaded ostream operator for printing of object data
     * @param out Stream to write output to
     * @param obj Object to print to stream
     * @return Stream where output was written to
     */
    std::ostream& operator<<(std::ostream& out, const corryvreckan::Object& obj);

    // Vector type declaration
    using ObjectVector = std::vector<std::shared_ptr<Object>>;
} // namespace corryvreckan

#endif // CORRYVRECKAN_OBJECT_H
