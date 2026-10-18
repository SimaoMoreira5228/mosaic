import MosaicCore.Proofs.StateKeys
import MosaicCore.Start

namespace MosaicCore

def Builder.cfg (b : Builder) (env : List (Var × Addr)) : Config :=
  { mem := b.mem, next := b.next, env := env, ks := [], result := none, defers := [] }

theorem Builder.fresh_fst (b : Builder) (v : Val) (e : Bool) : (b.fresh v e).1 = b.next := rfl

theorem Builder.fresh_mem (b : Builder) (v : Val) (e : Bool) :
    (b.fresh v e).2.mem = b.mem.set b.next (some v) := rfl

theorem Builder.fresh_next (b : Builder) (v : Val) (e : Bool) : (b.fresh v e).2.next = b.next + 1 :=
  rfl

theorem buildVal_ok (ty : Ty) :
    ¬ ty.hasBorrow = true → ∀ (b : Builder) (env : List (Var × Addr)) (tot : Cnt),
      Acct (b.cfg env) tot →
      ∃ n, Owns (buildVal false ty b).2.mem ty (buildVal false ty b).1 n ∧
        Acct ((buildVal false ty b).2.cfg env) (tot + n) ∧
        ∀ a, 0 < tot a → (buildVal false ty b).2.mem a = b.mem a := by
  induction ty with
  | unit =>
    intro _ b env tot hA
    exact ⟨0, Owns.unit, by simpa [buildVal] using hA.congr (Cnt.ext fun a => by simp),
      fun a _ => rfl⟩
  | int =>
    intro _ b env tot hA
    exact ⟨0, Owns.int 0, by simpa [buildVal] using hA.congr (Cnt.ext fun a => by simp),
      fun a _ => rfl⟩
  | lin =>
    intro _ b env tot hA
    have h0 := hA.free_next
    have hm : ∀ a, 0 < tot a → (b.mem.set b.next (some .unit)) a = b.mem a := fun a ha => by
      have : a ≠ b.next := fun e => by subst e; simp [Builder.cfg] at h0; omega
      simp [this]
    refine ⟨Cnt.one b.next, ?_, ?_, ?_⟩
    · simp only [buildVal]
      exact Owns.lin _ (by simp [Builder.fresh])
    · have := hA.alloc (c' := ((buildVal false .lin b).2.cfg env)) (v := .unit)
        (by simp [buildVal, Builder.fresh, Builder.cfg]) (by simp [buildVal, Builder.fresh, Builder.cfg])
      exact this
    · intro a ha
      simpa [buildVal, Builder.fresh] using hm a ha
  | sharedRef t => intro h; simp [Ty.hasBorrow] at h
  | mutRef t => intro h; simp [Ty.hasBorrow] at h
  | box t ih =>
    intro hb b env tot hA
    have hb' : ¬ t.hasBorrow = true := by simpa [Ty.hasBorrow] using hb
    obtain ⟨n, hown, hA1, hfr⟩ := ih hb' b env tot hA
    rcases hbv : buildVal false t b with ⟨v1, b1⟩
    simp only [hbv] at hown hA1 hfr
    have h0 := hA1.free_next
    simp only [Builder.cfg, Cnt.add_apply] at h0
    have hm : ∀ a, 0 < (tot + n) a → (b1.mem.set b1.next (some v1)) a = b1.mem a := fun a ha => by
      have : a ≠ b1.next := fun e => by subst e; simp at ha; omega
      simp [this]
    refine ⟨Cnt.one b1.next + n, ?_, ?_, ?_⟩
    · simp only [buildVal, hbv]
      exact Owns.box b1.next t v1 n _ (by simp [Builder.fresh]) (Owns.frame hown (fun a ha =>
        hm a (by simp; omega))) rfl
    · have := hA1.alloc (c' := (b1.fresh v1 false).2.cfg env) (v := v1)
        (by simp [Builder.fresh, Builder.cfg]) (by simp [Builder.fresh, Builder.cfg])
      simp only [buildVal, hbv]
      exact this.congr (Cnt.ext fun y => by simp [Builder.cfg] <;> omega)
    · intro a ha
      simp only [buildVal, hbv, Builder.fresh]
      simp only [Builder.cfg] at hA1
      have : a ≠ b1.next := fun e => by subst e; omega
      simp [this]
      exact hfr a ha
  | enum l r ihl ihr =>
    intro hb b env tot hA
    have hb1 : ¬ l.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    rcases hbv : buildVal false l b with ⟨v, b1⟩
    obtain ⟨n, hown, hA1, hfr⟩ := ihl hb1 b env tot hA
    simp only [hbv] at hown hA1 hfr
    refine ⟨n, ?_, ?_, ?_⟩
    · simp only [buildVal, hbv]
      exact Owns.enumLeft l r v n hown
    · simpa [buildVal, hbv] using hA1
    · intro a ha
      simpa [buildVal, hbv] using hfr a ha
  | pair l r ihl ihr =>
    intro hb b env tot hA
    have hb1 : ¬ l.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    have hb2 : ¬ r.hasBorrow = true := fun h => hb (by simp [Ty.hasBorrow, h])
    obtain ⟨n1, hown1, hA1, hfr1⟩ := ihl hb1 b env tot hA
    rcases hbv1 : buildVal false l b with ⟨v1, b1⟩
    simp only [hbv1] at hown1 hA1 hfr1
    obtain ⟨n2, hown2, hA2, hfr2⟩ := ihr hb2 b1 env (tot + n1) hA1
    rcases hbv2 : buildVal false r b1 with ⟨v2, b2⟩
    simp only [hbv2] at hown2 hA2 hfr2
    refine ⟨n1 + n2, ?_, ?_, ?_⟩
    · simp only [buildVal, hbv1, hbv2]
      exact Owns.pair l r v1 v2 n1 n2 _ (Owns.frame hown1 (fun a ha => hfr2 a (by simp; omega)))
        hown2 rfl
    · simp only [buildVal, hbv1, hbv2]
      exact hA2.congr (Cnt.ext fun y => by simp <;> omega)
    · intro a ha
      simp only [buildVal, hbv1, hbv2]
      rw [hfr2 a (by simp; omega)]
      exact hfr1 a ha

theorem bindParam_inv {σ σ' : AState} {p : Var × Ty} (h : bindParam σ p = .ok σ') :
    (σ.lookup p.1).isNone = true ∧ σ' = (p.1, paramEntry p.1 p.2) :: σ := by
  unfold bindParam at h
  simp only [Except.bind_eq_ok', require_ok, pure_ok] at h
  obtain ⟨_, hn, _, _, rfl⟩ := h
  exact ⟨hn, rfl⟩

theorem start_params :
    ∀ (params : List (Var × Ty)), (∀ p ∈ params, ¬ p.2.hasBorrow = true) →
      ∀ (σ : AState) (env : List (Var × Addr)) (b : Builder) (e : Cnt) (σ' : AState),
        EnvOK b.mem σ env e → NodupKeys σ → Acct (b.cfg env) e →
        params.foldlM bindParam σ = .ok σ' →
        ∃ e', EnvOK (bindStartParams params b env).1.mem σ' (bindStartParams params b env).2 e' ∧
          NodupKeys σ' ∧ Acct ((bindStartParams params b env).1.cfg (bindStartParams params b env).2) e'
  | [], _, σ, env, b, e, σ', hE, hN, hA, h => by
    simp [List.foldlM, pure, Except.pure] at h
    subst h
    exact ⟨e, hE, hN, hA⟩
  | (x, ty) :: rest, hnb, σ, env, b, e, σ', hE, hN, hA, h => by
    simp only [List.foldlM, Except.bind_eq_ok'] at h
    obtain ⟨σ1, hp, hr⟩ := h
    obtain ⟨hnone, rfl⟩ := bindParam_inv hp
    obtain ⟨n, hown, hA1, hfr⟩ := buildVal_ok ty (hnb (x, ty) (List.mem_cons_self ..)) b env e hA
    rcases hbv : buildVal false ty b with ⟨v, b1⟩
    simp only [hbv] at hown hA1 hfr
    have h0 := hA1.free_next
    simp only [Builder.cfg, Cnt.add_apply] at h0
    have hm : ∀ a, 0 < (e + n) a → (b1.mem.set b1.next (some v)) a = b1.mem a := fun a ha => by
      have : a ≠ b1.next := fun hh => by subst hh; simp at ha; omega
      simp [this]
    have hE1 : EnvOK (b1.fresh v false).2.mem ((x, paramEntry x ty) :: σ) ((x, b1.next) :: env)
        (Cnt.one b1.next + n + e) := by
      refine EnvOK.cons x _ b1.next n e _ σ env ⟨v, by simp [Builder.fresh], ?_⟩ ?_ rfl
      · exact Owns.frame hown (fun a ha => hm a (by simp; omega))
      · exact hE.frame (fun a ha => by
          have := hfr a (by omega)
          simp only [Builder.fresh_mem]
          rw [hm a (by simp; omega)]
          exact hfr a ha)
    have hA2 : Acct ((b1.fresh v false).2.cfg ((x, b1.next) :: env))
        (Cnt.one b1.next + n + e) := by
      have := hA1.alloc (c' := (b1.fresh v false).2.cfg ((x, b1.next) :: env)) (v := v)
        (by simp [Builder.fresh, Builder.cfg]) (by simp [Builder.fresh, Builder.cfg])
      exact this.congr (Cnt.ext fun y => by simp [Builder.cfg] <;> omega)
    have hN1 : NodupKeys ((x, paramEntry x ty) :: σ) := by
      have hk := lookup_none_not_mem (σ := σ) (by simpa using hnone)
      unfold NodupKeys at hN ⊢
      simp only [List.map_cons, List.nodup_cons]
      exact ⟨hk, hN⟩
    have := start_params rest (fun p hp => hnb p (List.mem_cons_of_mem _ hp)) _ _ _ _ _ hE1 hN1 hA2 hr
    simpa [bindStartParams, hbv, Builder.fresh_fst] using this

end MosaicCore
