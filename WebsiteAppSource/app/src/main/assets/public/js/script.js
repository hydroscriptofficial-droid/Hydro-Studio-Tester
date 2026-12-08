"use strict";

document.addEventListener("DOMContentLoaded", () => {
  const menuToggle = document.getElementById("menuToggle");
  const navigation = document.getElementById("navigation");
  const navLinks = document.querySelectorAll(".nav-link");
  const year = document.getElementById("year");

  if (year) {
    year.textContent = String(new Date().getFullYear());
  }

  if (menuToggle && navigation) {
    menuToggle.addEventListener("click", () => {
      const isOpen = navigation.classList.toggle("open");
      menuToggle.setAttribute("aria-expanded", String(isOpen));
    });
  }

  navLinks.forEach((link) => {
    link.addEventListener("click", () => {
      navigation?.classList.remove("open");
      menuToggle?.setAttribute("aria-expanded", "false");

      navLinks.forEach((item) => item.classList.remove("active"));
      link.classList.add("active");
    });
  });

  const sections = document.querySelectorAll("main section[id]");

  if ("IntersectionObserver" in window) {
    const observer = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        if (!entry.isIntersecting) return;

        navLinks.forEach((link) => {
          const target = link.getAttribute("href");
          link.classList.toggle(
            "active",
            target === "#" + entry.target.id
          );
        });
      });
    }, {
      threshold: 0.35
    });

    sections.forEach((section) => observer.observe(section));
  }
});
